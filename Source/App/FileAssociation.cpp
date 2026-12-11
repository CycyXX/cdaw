#include "FileAssociation.h"
#include "../Model/ProjectSession.h"
#include <cstring>

#if JUCE_WINDOWS
 #include <ShlObj.h>
#elif JUCE_LINUX
 #include <CDAWBinary.h>
#endif

namespace cdaw::FileAssociation
{
   #if JUCE_LINUX
    namespace
    {
        /** $XDG_DATA_HOME, or ~/.local/share. */
        juce::File dataHome()
        {
            auto home = juce::SystemStats::getEnvironmentVariable ("XDG_DATA_HOME", {});

            if (home.isNotEmpty() && juce::File::isAbsolutePath (home))
                return juce::File (home);

            return juce::File::getSpecialLocation (juce::File::userHomeDirectory).getChildFile (".local/share");
        }

        /** A command's path as the desktop entry spec wants it: quoted, with the characters that mean
            something inside quotes (" ` $ \) escaped, and % doubled, which would start a field code. */
        juce::String quoteForExec (const juce::String& path)
        {
            juce::String out = "\"";

            for (auto c : path)
            {
                if (c == '"' || c == '`' || c == '$' || c == '\\')
                    out << "\\\\" << juce::String::charToString (c);
                else if (c == '%')
                    out << "%%";
                else
                    out << juce::String::charToString (c);
            }

            return out + "\"";
        }

        /** Writes the file if its content differs. True if it was written (or already right). */
        bool writeIfChanged (const juce::File& file, const juce::String& text, bool& changed)
        {
            if (file.existsAsFile() && file.loadFileAsString() == text)
                return true;

            if (! file.getParentDirectory().createDirectory().wasOk() || ! file.replaceWithText (text))
                return false;

            changed = true;
            return true;
        }

        bool writeIfChanged (const juce::File& file, const void* data, size_t size, bool& changed)
        {
            juce::MemoryBlock existing;

            if (file.existsAsFile() && file.loadFileAsData (existing) && existing.getSize() == size
                 && std::memcmp (existing.getData(), data, size) == 0)
                return true;

            if (! file.getParentDirectory().createDirectory().wasOk() || ! file.replaceWithData (data, size))
                return false;

            changed = true;
            return true;
        }

        /** Refreshes the caches that desktops read the entries from. Quick, and fine if they aren't installed. */
        void run (const juce::StringArray& command)
        {
            juce::ChildProcess process;

            if (process.start (command, 0))
                process.waitForProcessToFinish (5000);
        }
    }
   #endif

    void registerIfNeeded()
    {
       #if JUCE_WINDOWS
        const juce::String classes = "HKEY_CURRENT_USER\\Software\\Classes\\";
        const juce::String progId = "CDAW.Project";
        const auto commandKey = classes + progId + "\\shell\\open\\command\\";

        auto exe = juce::File::getSpecialLocation (juce::File::currentExecutableFile);
        auto command = "\"" + exe.getFullPathName() + "\" \"%1\"";
        auto existing = juce::WindowsRegistry::getValue (commandKey);

        if (existing == command
             && juce::WindowsRegistry::getValue (classes + ProjectSession::projectFileSuffix + "\\") == progId)
            return;

        const bool isDevBuild = exe.getFullPathName().containsIgnoreCase ("\\build\\");
        const auto registeredExe = juce::File (existing.fromFirstOccurrenceOf ("\"", false, false)
                                                       .upToFirstOccurrenceOf ("\"", false, false));

        if (isDevBuild && existing.isNotEmpty() && registeredExe.existsAsFile())
            return;

        bool ok = juce::WindowsRegistry::setValue (classes + ProjectSession::projectFileSuffix + "\\", progId);
        ok = ok && juce::WindowsRegistry::setValue (classes + progId + "\\", juce::String ("CDAW Project"));
        ok = ok && juce::WindowsRegistry::setValue (classes + progId + "\\DefaultIcon\\", "\"" + exe.getFullPathName() + "\",0");
        ok = ok && juce::WindowsRegistry::setValue (commandKey, command);

        if (ok)
        {
            SHChangeNotify (SHCNE_ASSOCCHANGED, SHCNF_IDLIST, nullptr, nullptr);
            juce::Logger::writeToLog ("Registered .cdaw files with " + exe.getFullPathName());
        }
        else
        {
            juce::Logger::writeToLog ("Could not register the .cdaw file type");
        }
       #elif JUCE_LINUX
        // Per user, in the XDG data folders: a desktop entry that opens a project with this executable, the
        // MIME type for *.cdaw files and the icons. No root rights needed; nothing outside the home folder.
        const auto exe = juce::File::getSpecialLocation (juce::File::currentExecutableFile);
        const auto data = dataHome();
        const auto desktopFile = data.getChildFile ("applications/cdaw.desktop");

        const juce::String entry = "[Desktop Entry]\n"
                                   "Type=Application\n"
                                   "Name=CDAW\n"
                                   "GenericName=Digital Audio Workstation\n"
                                   "Comment=Record, edit and mix songs\n"
                                   "Exec=" + quoteForExec (exe.getFullPathName()) + " %f\n"
                                   "Icon=cdaw\n"
                                   "Terminal=false\n"
                                   "Categories=AudioVideo;Audio;Midi;Sequencer;Music;\n"
                                   "MimeType=application/x-cdaw-project;\n"
                                   "StartupWMClass=CDAW\n";

        // A build from the build/ folder only claims the association when none exists or the registered
        // exe is gone, so a development build doesn't take it from the published one.
        const bool isDevBuild = exe.getFullPathName().contains ("/build/");

        if (isDevBuild && desktopFile.existsAsFile())
        {
            auto registered = desktopFile.loadFileAsString().fromFirstOccurrenceOf ("Exec=\"", false, false)
                                         .upToFirstOccurrenceOf ("\"", false, false);

            if (juce::File (registered).existsAsFile())
                return;
        }

        const juce::String mimeXml = juce::String ("<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
                                     "<mime-info xmlns=\"http://www.freedesktop.org/standards/shared-mime-info\">\n"
                                     "  <mime-type type=\"application/x-cdaw-project\">\n"
                                     "    <comment>CDAW Project</comment>\n"
                                     "    <glob pattern=\"*") + ProjectSession::projectFileSuffix
                                     + "\"/>\n"
                                       "    <icon name=\"cdaw\"/>\n"
                                       "  </mime-type>\n"
                                       "</mime-info>\n";

        bool desktopChanged = false, mimeChanged = false, iconChanged = false;

        bool ok = writeIfChanged (desktopFile, entry, desktopChanged);
        ok = ok && writeIfChanged (data.getChildFile ("mime/packages/cdaw.xml"), mimeXml, mimeChanged);
        ok = ok && writeIfChanged (data.getChildFile ("icons/hicolor/512x512/apps/cdaw.png"),
                                   CDAWBinary::cdawlogo1024_png, (size_t) CDAWBinary::cdawlogo1024_pngSize, iconChanged);
        ok = ok && writeIfChanged (data.getChildFile ("icons/hicolor/64x64/apps/cdaw.png"),
                                   CDAWBinary::cdawlogosmall_png, (size_t) CDAWBinary::cdawlogosmall_pngSize, iconChanged);

        if (! ok)
        {
            juce::Logger::writeToLog ("Could not register the .cdaw file type");
            return;
        }

        if (mimeChanged)    run ({ "update-mime-database", data.getChildFile ("mime").getFullPathName() });
        if (desktopChanged) run ({ "update-desktop-database", data.getChildFile ("applications").getFullPathName() });
        if (iconChanged)    run ({ "gtk-update-icon-cache", "-q", "-t", data.getChildFile ("icons/hicolor").getFullPathName() });

        if (desktopChanged || mimeChanged || iconChanged)
            juce::Logger::writeToLog ("Registered .cdaw files with " + exe.getFullPathName());
       #endif
    }
}
