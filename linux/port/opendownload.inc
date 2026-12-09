static void openDownloadPage() {
    std::string url = g.settings.latestUrl.rfind("https://github.com/", 0) == 0 ? g.settings.latestUrl : kReleasesPage;
    openWithDesktop(url);
}


/// Opens a text file that ships with the program (LICENSE.txt, THIRD-PARTY-NOTICES.txt): beside it in
/// the tar.gz, in usr/share/doc/dropocalypse in the AppImage. Falls back to the license on GitHub.
static void openLicenseDoc(const char* name) {
    std::error_code ec;
    std::vector<std::filesystem::path> dirs;
    std::filesystem::path exe = std::filesystem::read_symlink("/proc/self/exe", ec);
    if (!ec) {
        dirs.push_back(exe.parent_path());
        dirs.push_back(exe.parent_path().parent_path() / "share" / "doc" / "dropocalypse");
    }
    if (const char* appdir = std::getenv("APPDIR")) dirs.push_back(std::filesystem::path(appdir) / "usr/share/doc/dropocalypse");
    for (const auto& d : dirs) {
        std::filesystem::path p = d / name;
        if (std::filesystem::exists(p, ec)) {
            openWithDesktop(p.string());
            return;
        }
    }
    openWithDesktop("https://github.com/allenrobberson/dropocalypse/blob/main/LICENSE");
}
