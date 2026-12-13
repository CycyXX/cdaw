#include "DebugProfiler.h"

#if JUCE_WINDOWS
 #include <windows.h>
 #include <tlhelp32.h>
 #include <dbghelp.h>
 #include <thread>
 #include <map>
 #pragma comment (lib, "dbghelp.lib")
 #pragma comment (lib, "winmm.lib")
#elif JUCE_LINUX
 #include <atomic>
 #include <cerrno>
 #include <csignal>
 #include <cstdlib>
 #include <cstring>
 #include <cxxabi.h>
 #include <dirent.h>
 #include <dlfcn.h>
 #include <elf.h>
 #include <execinfo.h>
 #include <map>
 #include <mutex>
 #include <sys/syscall.h>
 #include <thread>
 #include <unistd.h>
#endif

namespace cdaw::DebugProfiler
{
   #if JUCE_WINDOWS
    namespace
    {
        constexpr int maxFrames = 48;
        constexpr int maxSamples = 200000;

        struct Sample
        {
            DWORD64 pcs[maxFrames];
            int numFrames = 0;
        };

        /** Unwinds a suspended thread's stack without allocating (the thread may hold the heap lock). */
        int unwind (CONTEXT ctx, DWORD64* pcs)
        {
            int n = 0;

            while (n < maxFrames && ctx.Rip != 0)
            {
                pcs[n++] = ctx.Rip;

                DWORD64 imageBase = 0;
                auto* fn = RtlLookupFunctionEntry (ctx.Rip, &imageBase, nullptr);

                if (fn == nullptr)
                {
                    // Leaf function: the return address is on top of the stack.
                    ctx.Rip = *reinterpret_cast<DWORD64*> (ctx.Rsp);
                    ctx.Rsp += 8;
                    continue;
                }

                void* handlerData = nullptr;
                DWORD64 establisher = 0;
                RtlVirtualUnwind (UNW_FLAG_NHANDLER, imageBase, ctx.Rip, fn, &ctx, &handlerData, &establisher, nullptr);
            }

            return n;
        }

        juce::String nameFor (HANDLE process, DWORD64 address, std::map<DWORD64, juce::String>& cache)
        {
            if (auto it = cache.find (address); it != cache.end())
                return it->second;

            alignas (SYMBOL_INFO) char buffer[sizeof (SYMBOL_INFO) + 512] = {};
            auto* symbol = reinterpret_cast<SYMBOL_INFO*> (buffer);
            symbol->SizeOfStruct = sizeof (SYMBOL_INFO);
            symbol->MaxNameLen = 511;

            DWORD64 displacement = 0;
            juce::String name = SymFromAddr (process, address, &displacement, symbol)
                                    ? juce::String (symbol->Name)
                                    : juce::String::toHexString ((juce::int64) address);
            cache[address] = name;
            return name;
        }

        void report (const std::vector<Sample>& samples, double seconds)
        {
            auto process = GetCurrentProcess();
            SymSetOptions (SYMOPT_UNDNAME | SYMOPT_DEFERRED_LOADS);
            SymInitialize (process, nullptr, TRUE);

            std::map<DWORD64, juce::String> names;
            std::map<juce::String, int> self, inclusive;

            for (auto& s : samples)
            {
                if (s.numFrames == 0)
                    continue;

                ++self[nameFor (process, s.pcs[0], names)];

                juce::StringArray seen;
                for (int i = 0; i < s.numFrames; ++i)
                {
                    auto n = nameFor (process, s.pcs[i], names);
                    if (! seen.contains (n))
                    {
                        seen.add (n);
                        ++inclusive[n];
                    }
                }
            }

            SymCleanup (process);

            auto top = [&] (const std::map<juce::String, int>& counts, const char* title, int limit)
            {
                std::vector<std::pair<int, juce::String>> sorted;
                for (auto& [n, c] : counts)
                    sorted.push_back ({ c, n });
                std::sort (sorted.rbegin(), sorted.rend());

                juce::String text = "PROFILE " + juce::String (title) + " (" + juce::String ((int) samples.size()) + " samples over "
                                    + juce::String (seconds, 1) + " s):\n";
                for (int i = 0; i < juce::jmin (limit, (int) sorted.size()); ++i)
                    text << "  " << juce::String (100.0 * sorted[(size_t) i].first / juce::jmax<size_t> (1, samples.size()), 1)
                         << "%  " << sorted[(size_t) i].second.substring (0, 140) << "\n";

                juce::Logger::writeToLog (text);
            };

            top (self, "self time", 30);
            top (inclusive, "inclusive time", 60);
        }
    }

    /** The thread of this process (other than the caller) that used the most CPU over `ms`. */
    static HANDLE findHottestThread (DWORD exclude, int ms)
    {
        auto snapshotTimes = []
        {
            std::map<DWORD, ULONGLONG> times;
            auto snap = CreateToolhelp32Snapshot (TH32CS_SNAPTHREAD, 0);
            THREADENTRY32 te { sizeof (te) };

            for (BOOL ok = Thread32First (snap, &te); ok; ok = Thread32Next (snap, &te))
            {
                if (te.th32OwnerProcessID != GetCurrentProcessId())
                    continue;

                if (auto h = OpenThread (THREAD_QUERY_INFORMATION, FALSE, te.th32ThreadID))
                {
                    FILETIME c, e, k, u;
                    if (GetThreadTimes (h, &c, &e, &k, &u))
                        times[te.th32ThreadID] = (((ULONGLONG) u.dwHighDateTime << 32) | u.dwLowDateTime)
                                               + (((ULONGLONG) k.dwHighDateTime << 32) | k.dwLowDateTime);
                    CloseHandle (h);
                }
            }

            CloseHandle (snap);
            return times;
        };

        auto before = snapshotTimes();
        Sleep ((DWORD) ms);
        auto after = snapshotTimes();

        DWORD best = 0;
        ULONGLONG bestDelta = 0;

        for (auto& [id, t] : after)
            if (id != exclude && before.count (id) && t - before[id] > bestDelta)
            {
                bestDelta = t - before[id];
                best = id;
            }

        juce::Logger::writeToLog ("PROFILE hottest thread " + juce::String ((int) best) + ": "
                                  + juce::String (bestDelta / 10000.0 / ms * 100.0, 1) + "% of a core");
        return best != 0 ? OpenThread (THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT | THREAD_QUERY_INFORMATION, FALSE, best) : nullptr;
    }

    void start (double seconds, bool hottestThread)
    {
        HANDLE target = nullptr;

        if (! hottestThread)
            DuplicateHandle (GetCurrentProcess(), GetCurrentThread(), GetCurrentProcess(), &target,
                             THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT | THREAD_QUERY_INFORMATION, FALSE, 0);

        std::thread ([target, seconds, hottestThread]() mutable
        {
            if (hottestThread)
                target = findHottestThread (GetCurrentThreadId(), 2000);

            if (target == nullptr)
                return;

            // Allocate everything up front: nothing may allocate while the target is suspended.
            auto samples = std::make_unique<std::vector<Sample>>();
            samples->resize ((size_t) maxSamples);
            size_t count = 0;

            timeBeginPeriod (1);
            const auto end = juce::Time::getMillisecondCounterHiRes() + seconds * 1000.0;

            while (juce::Time::getMillisecondCounterHiRes() < end && count < (size_t) maxSamples)
            {
                Sleep (1);

                if (SuspendThread (target) == (DWORD) -1)
                    break;

                CONTEXT ctx {};
                ctx.ContextFlags = CONTEXT_FULL;

                if (GetThreadContext (target, &ctx))
                {
                    auto& s = (*samples)[count++];
                    s.numFrames = unwind (ctx, s.pcs);
                }

                ResumeThread (target);
            }

            timeEndPeriod (1);
            CloseHandle (target);
            samples->resize (count);
            report (*samples, seconds);
        }).detach();
    }
    void* currentThreadHandle()
    {
        HANDLE h = nullptr;
        DuplicateHandle (GetCurrentProcess(), GetCurrentThread(), GetCurrentProcess(), &h,
                         THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT | THREAD_QUERY_INFORMATION, FALSE, 0);
        return h;
    }

    void releaseThreadHandle (void* h)
    {
        if (h != nullptr)
            CloseHandle (static_cast<HANDLE> (h));
    }

    juce::String captureStack (void* threadHandle)
    {
        auto target = static_cast<HANDLE> (threadHandle);
        if (target == nullptr)
            return {};

        // Nothing may allocate while the thread is suspended (it may hold the heap lock).
        Sample sample;

        if (SuspendThread (target) == (DWORD) -1)
            return {};

        CONTEXT ctx {};
        ctx.ContextFlags = CONTEXT_FULL;
        if (GetThreadContext (target, &ctx))
            sample.numFrames = unwind (ctx, sample.pcs);

        ResumeThread (target);

        auto process = GetCurrentProcess();
        SymSetOptions (SYMOPT_UNDNAME | SYMOPT_DEFERRED_LOADS);
        SymInitialize (process, nullptr, TRUE);
        std::map<DWORD64, juce::String> names;
        juce::String text;

        for (int i = 0; i < sample.numFrames; ++i)
        {
            juce::String module ("?");
            HMODULE handle = nullptr;
            wchar_t path[MAX_PATH] = {};

            if (GetModuleHandleExW (GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                                    reinterpret_cast<LPCWSTR> (sample.pcs[i]), &handle)
                && GetModuleFileNameW (handle, path, MAX_PATH) > 0)
                module = juce::File (juce::String (path)).getFileName();

            text << "    " << module << "!" << nameFor (process, sample.pcs[i], names).substring (0, 120) << "\n";
        }

        SymCleanup (process);
        return text;
    }
   #elif JUCE_LINUX
    // Linux: there is no way to suspend another thread and read its registers, so the thread is asked to
    // take its own stack: a realtime signal sent to it with tgkill runs a handler on that thread, which
    // records backtrace() into a buffer prepared in advance (nothing may allocate in a signal handler).
    // Function names come from dladdr where a module exports them, and otherwise from the module's own
    // ELF symbol table (read below), so frames in the program read like those in a Windows stack without
    // exporting CDAW's symbols: that would let plugins loaded into the process bind to them.
    namespace
    {
        constexpr int maxFrames = 48;
        constexpr int maxSamples = 200000;

        struct Sample
        {
            void* pcs[maxFrames];
            int numFrames = 0;
        };

        /** What the handle given out by currentThreadHandle() points at. */
        struct ThreadRef { pid_t tid; };

        pid_t currentTid()      { return (pid_t) ::syscall (SYS_gettid); }
        int sampleSignal()      { return SIGRTMIN + 4; }

        // The handler touches only these two. One sample at a time (they share the slot).
        std::atomic<Sample*> slot { nullptr };
        std::atomic<bool> done { false };
        std::mutex oneAtATime;

        void onSignal (int, siginfo_t*, void*)
        {
            const int savedErrno = errno;

            if (auto* s = slot.load())
            {
                void* frames[maxFrames + 2];
                const int n = backtrace (frames, maxFrames + 2);
                const int skip = n < 2 ? n : 2;     // this handler, and the kernel's signal return

                s->numFrames = n - skip;
                for (int i = 0; i < s->numFrames; ++i)
                    s->pcs[i] = frames[i + skip];
            }

            done.store (true);
            errno = savedErrno;
        }

        void installHandler()
        {
            static const bool installed = []
            {
                void* warmUp[4];
                backtrace (warmUp, 4);      // the first call loads the unwinder, which allocates: not in the handler

                struct sigaction action {};
                action.sa_sigaction = onSignal;
                action.sa_flags = SA_SIGINFO | SA_RESTART;
                sigemptyset (&action.sa_mask);
                return sigaction (sampleSignal(), &action, nullptr) == 0;
            }();

            juce::ignoreUnused (installed);
        }

        /** Has thread `tid` record its stack into `out`. False if it didn't answer within `timeoutMs`
            (`out` must stay alive: a late answer would still write to it). */
        bool sampleThread (pid_t tid, Sample& out, int timeoutMs)
        {
            std::lock_guard<std::mutex> lock (oneAtATime);
            installHandler();
            out.numFrames = 0;
            done.store (false);
            slot.store (&out);

            if (::syscall (SYS_tgkill, ::getpid(), tid, sampleSignal()) != 0)
            {
                slot.store (nullptr);
                return false;
            }

            const auto giveUp = juce::Time::getMillisecondCounterHiRes() + timeoutMs;

            while (! done.load())
            {
                if (juce::Time::getMillisecondCounterHiRes() > giveUp)
                {
                    slot.store (nullptr);
                    return false;
                }

                std::this_thread::sleep_for (std::chrono::microseconds (50));
            }

            slot.store (nullptr);
            return true;
        }

        /** The functions of one module, from its ELF symbol table (the static one, which the linker keeps
            unless the file is stripped). dladdr only knows what a module exports. */
        class SymbolTable
        {
        public:
            explicit SymbolTable (const juce::File& file)
            {
               #if JUCE_64BIT
                mapped = std::make_unique<juce::MemoryMappedFile> (file, juce::MemoryMappedFile::readOnly);

                if (mapped->getData() == nullptr || mapped->getSize() < sizeof (Elf64_Ehdr))
                    return;

                auto* base = static_cast<const char*> (mapped->getData());
                auto* header = reinterpret_cast<const Elf64_Ehdr*> (base);

                if (std::memcmp (header->e_ident, ELFMAG, SELFMAG) != 0 || header->e_ident[EI_CLASS] != ELFCLASS64
                     || header->e_shoff == 0 || header->e_shoff + (size_t) header->e_shnum * sizeof (Elf64_Shdr) > mapped->getSize())
                    return;

                isSharedObject = header->e_type == ET_DYN;
                auto* sections = reinterpret_cast<const Elf64_Shdr*> (base + header->e_shoff);

                for (int i = 0; i < header->e_shnum; ++i)
                {
                    if (sections[i].sh_type != SHT_SYMTAB || sections[i].sh_link >= header->e_shnum)
                        continue;

                    auto& strings = sections[sections[i].sh_link];
                    if (sections[i].sh_offset + sections[i].sh_size > mapped->getSize() || strings.sh_offset + strings.sh_size > mapped->getSize())
                        return;

                    stringTable = base + strings.sh_offset;
                    stringTableSize = strings.sh_size;
                    auto* symbols = reinterpret_cast<const Elf64_Sym*> (base + sections[i].sh_offset);

                    for (size_t n = 0; n < sections[i].sh_size / sizeof (Elf64_Sym); ++n)
                        if (ELF64_ST_TYPE (symbols[n].st_info) == STT_FUNC && symbols[n].st_shndx != SHN_UNDEF
                             && symbols[n].st_size > 0 && symbols[n].st_name < stringTableSize)
                            functions.push_back ({ symbols[n].st_value, symbols[n].st_size, symbols[n].st_name });

                    std::sort (functions.begin(), functions.end(), [] (auto& a, auto& b) { return a.address < b.address; });
                    return;
                }
               #else
                juce::ignoreUnused (file);
               #endif
            }

            /** The (mangled) name of the function that holds `address` in this module, or null. */
            const char* find (const void* pc, const void* moduleBase) const
            {
                const auto target = (juce::uint64) reinterpret_cast<juce::pointer_sized_int> (pc)
                                    - (isSharedObject ? (juce::uint64) reinterpret_cast<juce::pointer_sized_int> (moduleBase) : 0);

                auto it = std::upper_bound (functions.begin(), functions.end(), target,
                                            [] (juce::uint64 v, const Function& f) { return v < f.address; });

                if (it == functions.begin())
                    return nullptr;

                --it;
                return target < it->address + it->size ? stringTable + it->name : nullptr;
            }

        private:
            struct Function { juce::uint64 address, size; juce::uint32 name; };

            std::unique_ptr<juce::MemoryMappedFile> mapped;
            std::vector<Function> functions;
            const char* stringTable = nullptr;
            size_t stringTableSize = 0;
            bool isSharedObject = true;
        };

        /** The symbol name for an address in the module `info` says it's in, from that module's symbol
            table. Reads each module's table once, the first time it's asked. Not for signal handlers. */
        const char* lookUpInSymbolTable (const void* pc, const Dl_info& info)
        {
            static std::mutex lock;
            static std::map<const void*, std::unique_ptr<SymbolTable>> tables;
            static const void* const programBase = [] { Dl_info self {}; ::dladdr (reinterpret_cast<void*> (&lookUpInSymbolTable), &self); return self.dli_fbase; }();

            std::lock_guard<std::mutex> guard (lock);
            auto& table = tables[info.dli_fbase];

            if (table == nullptr)
            {
                // The main program's dli_fname is how it was started (possibly a relative path): use the real one.
                const auto file = info.dli_fbase == programBase ? juce::File ("/proc/self/exe")
                                                                : juce::File (juce::String::fromUTF8 (info.dli_fname != nullptr ? info.dli_fname : ""));
                table = std::make_unique<SymbolTable> (file);
            }

            return table->find (pc, info.dli_fbase);
        }

        /** "module!function" (or just the function). A return address points after its call, which can be
            the next function's first byte if the call never returns: look up the call instead. */
        juce::String describe (void* pc, bool withModule, bool isReturnAddress)
        {
            auto* lookup = reinterpret_cast<void*> (reinterpret_cast<juce::pointer_sized_int> (pc) - (isReturnAddress ? 1 : 0));
            Dl_info info {};

            if (::dladdr (lookup, &info) == 0)
                return juce::String::toHexString ((juce::int64) pc);

            juce::String name;
            const char* mangled = info.dli_sname != nullptr ? info.dli_sname : lookUpInSymbolTable (lookup, info);

            if (mangled != nullptr)
            {
                int status = 0;
                std::unique_ptr<char, decltype (&std::free)> demangled (abi::__cxa_demangle (mangled, nullptr, nullptr, &status),
                                                                        &std::free);
                name = status == 0 && demangled != nullptr ? juce::String::fromUTF8 (demangled.get())
                                                           : juce::String::fromUTF8 (mangled);
            }
            else
            {
                // No name in the symbol table: the offset in its module is enough for addr2line.
                name = "+0x" + juce::String::toHexString ((juce::int64) ((char*) pc - (char*) info.dli_fbase));
            }

            if (withModule)
                return (info.dli_fname != nullptr ? juce::File (juce::String::fromUTF8 (info.dli_fname)).getFileName() : juce::String ("?"))
                       + "!" + name;

            return name;
        }

        void report (const std::vector<Sample>& samples, double seconds)
        {
            std::map<void*, juce::String> names;
            auto nameFor = [&] (void* pc, bool isReturnAddress) -> const juce::String&
            {
                auto it = names.find (pc);
                return it != names.end() ? it->second : names.emplace (pc, describe (pc, false, isReturnAddress)).first->second;
            };

            std::map<juce::String, int> self, inclusive;

            for (auto& s : samples)
            {
                if (s.numFrames == 0)
                    continue;

                ++self[nameFor (s.pcs[0], false)];

                juce::StringArray seen;
                for (int i = 0; i < s.numFrames; ++i)
                {
                    auto n = nameFor (s.pcs[i], false);
                    if (! seen.contains (n))
                    {
                        seen.add (n);
                        ++inclusive[n];
                    }
                }
            }

            auto top = [&] (const std::map<juce::String, int>& counts, const char* title, int limit)
            {
                std::vector<std::pair<int, juce::String>> sorted;
                for (auto& [n, c] : counts)
                    sorted.push_back ({ c, n });
                std::sort (sorted.rbegin(), sorted.rend());

                juce::String text = "PROFILE " + juce::String (title) + " (" + juce::String ((int) samples.size()) + " samples over "
                                    + juce::String (seconds, 1) + " s):\n";
                for (int i = 0; i < juce::jmin (limit, (int) sorted.size()); ++i)
                    text << "  " << juce::String (100.0 * sorted[(size_t) i].first / juce::jmax<size_t> (1, samples.size()), 1)
                         << "%  " << sorted[(size_t) i].second.substring (0, 140) << "\n";

                juce::Logger::writeToLog (text);
            };

            top (self, "self time", 30);
            top (inclusive, "inclusive time", 60);
        }

        /** CPU ticks (user + system) each thread of this process has used so far, by thread id. */
        std::map<pid_t, juce::uint64> threadCpuTicks()
        {
            std::map<pid_t, juce::uint64> ticks;

            for (auto& entry : juce::File ("/proc/self/task").findChildFiles (juce::File::findDirectories, false))
            {
                auto stat = entry.getChildFile ("stat").loadFileAsString();
                // "tid (name) S ppid ..." The name can hold spaces and brackets: parse after the last ')'.
                auto fields = juce::StringArray::fromTokens (stat.fromLastOccurrenceOf (")", false, false).trim(), " ", "");

                if (fields.size() > 12)
                    ticks[(pid_t) entry.getFileName().getIntValue()] = (juce::uint64) fields[11].getLargeIntValue()
                                                                       + (juce::uint64) fields[12].getLargeIntValue();
            }

            return ticks;
        }

        /** The thread of this process (other than `exclude`) that used the most CPU over `ms`. */
        pid_t findHottestThread (pid_t exclude, int ms)
        {
            auto before = threadCpuTicks();
            std::this_thread::sleep_for (std::chrono::milliseconds (ms));
            auto after = threadCpuTicks();

            pid_t best = 0;
            juce::uint64 bestDelta = 0;

            for (auto& [tid, t] : after)
                if (tid != exclude && before.count (tid) && t - before[tid] > bestDelta)
                {
                    bestDelta = t - before[tid];
                    best = tid;
                }

            const double ticksPerSecond = (double) ::sysconf (_SC_CLK_TCK);
            juce::Logger::writeToLog ("PROFILE hottest thread " + juce::String ((int) best) + ": "
                                      + juce::String (bestDelta / ticksPerSecond / (ms / 1000.0) * 100.0, 1) + "% of a core");
            return best;
        }
    }

    void start (double seconds, bool hottestThread)
    {
        const pid_t caller = currentTid();

        std::thread ([=]
        {
            const pid_t target = hottestThread ? findHottestThread (currentTid(), 2000) : caller;

            if (target == 0)
                return;

            // Allocate everything up front: the sampled thread must never wait for the heap.
            auto samples = std::make_unique<std::vector<Sample>>();
            samples->resize ((size_t) maxSamples);
            size_t count = 0;

            const auto end = juce::Time::getMillisecondCounterHiRes() + seconds * 1000.0;

            while (juce::Time::getMillisecondCounterHiRes() < end && count < (size_t) maxSamples)
            {
                std::this_thread::sleep_for (std::chrono::milliseconds (1));

                if (sampleThread (target, (*samples)[count], 100))
                    ++count;
            }

            samples->resize (count);
            report (*samples, seconds);
        }).detach();
    }

    void* currentThreadHandle()
    {
        return new ThreadRef { currentTid() };
    }

    void releaseThreadHandle (void* h)
    {
        delete static_cast<ThreadRef*> (h);
    }

    juce::String captureStack (void* threadHandle)
    {
        if (threadHandle == nullptr)
            return {};

        // Static: if the thread answers after we gave up, its answer still has somewhere to go.
        static Sample sample;
        static std::mutex oneCapture;
        std::lock_guard<std::mutex> lock (oneCapture);

        if (! sampleThread (static_cast<ThreadRef*> (threadHandle)->tid, sample, 1000))
            return "    (the thread didn't answer)\n";

        juce::String text;

        for (int i = 0; i < sample.numFrames; ++i)
            text << "    " << describe (sample.pcs[i], true, i > 0).substring (0, 120) << "\n";

        return text;
    }
   #else
    void start (double, bool) {}
    void* currentThreadHandle()             { return nullptr; }
    void releaseThreadHandle (void*)        {}
    juce::String captureStack (void*)       { return {}; }
   #endif
}
