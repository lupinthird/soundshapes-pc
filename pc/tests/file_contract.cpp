#define main soundshapes_host_entry
#include "../src/gm_run.cpp"
#undef main

#include <cerrno>

int main() {
    char directory[] = "/tmp/soundshapes-file-contract-XXXXXX";
    if (!mkdtemp(directory)) return 1;
    const std::filesystem::path root(directory);
    const auto previousSaveDirectory = g_saveDirectory;
    const bool previousMemorySaves = g_memorySaves;
    const auto previousSavedFiles = g_savedFiles;
    const auto previousLegacyRequests = g_legacySaveRequests;
    const bool previousLegacyLock = g_legacySaveLocked;
    const int previousServiceFlags = g_saveServiceFlags;
    const size_t previousTicketCount = g_saveRequests.size();
    auto* previousVfs = g_vfs;
    g_saveDirectory = root;
    g_memorySaves = false;
    g_savedFiles.clear();
    g_legacySaveRequests.clear();
    g_legacySaveLocked = false;
    int status = 0;
    {
        Vfs vfs;
        vfs.mountDirectory(root.string());
        g_vfs = &vfs;
        gmMachine machine;
        machine.RegisterLibraryFunction("FILE", gm_file);
        machine.RegisterLibraryFunction("FILE_IsExists", gm_fileIsExists);
        machine.RegisterLibraryFunction("FILEHELPER_CopyFile", gm_copyFile);
        machine.RegisterLibraryFunction("FILEHELPER_LoadString", gm_loadFileString);
        machine.RegisterLibraryFunction("FILEHELPER_EnsurePathExists", gm_ensureFilePath);
        machine.RegisterLibraryFunction("FILEHELPER_GetFileListing", gm_fileListing);
        machine.RegisterLibraryFunction("SAVEDATA_AddString", gm_addSaveString);
        machine.RegisterLibraryFunction("SAVEDATA_AddCompressedString", gm_addCompressedSaveString);
        machine.RegisterLibraryFunction("SAVEDATA_SaveAll", gm_saveAll);
        auto execute = [&](const char* script) {
            if (machine.ExecuteString(script) == 0) return true;
            dumpLog(machine);
            return false;
        };
        if (!execute(R"GM(
            global ok=1;
            global f=FILE(0);
            if (f.readAll()!="" || f.write("closed")!=0) { global ok=-1; }
            if (!f.openForWrite("text.dat") || !f.write("alpha\n")) { global ok=-2; }
            f.close();
            f.close();
            if (!f.openForAppend("text.dat") || !f.write("beta")) { global ok=-3; }
            if (!f.openForRead("text.dat") || f.readAll()!="alpha\nbeta" || f.readAll()!="") {
                global ok=-4;
            }
            if (f.openForRead("absent.dat") || f.readAll()!="" || f.write("closed")!=0) {
                global ok=-5;
            }
            global defaultFile=FILE();
            if (!defaultFile.openForRead("text.dat") || defaultFile.readAll()!="alpha\nbeta") {
                global ok=-6;
            }
            defaultFile.close();
            global unsupported=FILE(2);
            if (unsupported.openForWrite("unsupported.dat")) { global ok=-7; }
            if (defaultFile.openForWrite("../escape.dat") ||
                defaultFile.openForWrite("retail.gm") ||
                defaultFile.openForWrite("game_data.psarc")) { global ok=-8; }
            global collected=FILE(0);
            collected.openForWrite("collected.dat");
            collected.write("closed by GC");
        )GM")) status = 1;
        const gmVariable object = machine.GetGlobals()->Get(&machine, "collected");
        if (!status) {
            auto* user = (gmUserObject*)GM_MOBJECT(&machine, object.m_value.m_ref);
            const int descriptor = fileno(static_cast<NativeFile*>(user->m_user)->stream);
            machine.GetGlobals()->Set(&machine, "collected", gmVariable(GM_NULL, 0));
            machine.CollectGarbage(true);
            errno = 0;
            if (fcntl(descriptor, F_GETFD) != -1 || errno != EBADF ||
                readSave("collected.dat") != std::optional<std::string>("closed by GC")) status = 1;
        }
        {
            const char bytes[] = {'a', '\0', 'b'};
            std::ofstream output(root / "binary.dat", std::ios::binary);
            output.write(bytes, sizeof(bytes));
        }
        if (!execute(R"GM(
            if (!f.openForRead("binary.dat",0) || f.readAll()!="a" || f.readAll()!="") {
                global ok=-9;
            }
            f.close();
            global binaryRead=FILEHELPER_LoadString("binary.dat");
            global saveRead=FILEHELPER_LoadString("text.dat",0);
            global missingRead=FILEHELPER_LoadString("missing.dat");
            global ensureResult=FILEHELPER_EnsurePathExists("nested/deep/empty.dat",1);
            global escapeResult=FILEHELPER_EnsurePathExists("../escape/empty.dat",1);
            if (binaryRead!="a" || saveRead!="alpha\nbeta" || missingRead!=null ||
                ensureResult!=0 || escapeResult!=0) { global ok=-22; }
            if (!defaultFile.openForWrite("nested/deep/empty.dat")) { global ok=-23; }
            defaultFile.close();
            global emptyRead=FILEHELPER_LoadString("nested/deep/empty.dat");
            if (emptyRead!="") { global ok=-24; }
            FILEHELPER_EnsurePathExists("listing/empty.dat",1);
            defaultFile.openForWrite("listing/empty.dat");
            defaultFile.close();
            defaultFile.openForWrite("listing/filled.bin");
            defaultFile.write("data");
            defaultFile.close();
            FILEHELPER_EnsurePathExists("listing/nested/hidden.dat",1);
            defaultFile.openForWrite("listing/nested/hidden.dat");
            defaultFile.close();
            global listing=FILEHELPER_GetFileListing("listing");
            global listingByCase=FILEHELPER_GetFileListing("LiStInG/",1);
            if (listing.size!=2 || listingByCase.size!=2 ||
                !((listing[0]=="empty.dat" && listing[1]=="filled.bin") ||
                  (listing[1]=="empty.dat" && listing[0]=="filled.bin")) ||
                FILEHELPER_GetFileListing("missing").size!=0 ||
                FILEHELPER_GetFileListing("../escape").size!=0) { global ok=-26; }
        )GM")) status = 1;
        const gmVariable emptyRead = machine.GetGlobals()->Get(&machine, "emptyRead");
        if (emptyRead.m_type != GM_STRING ||
            std::strcmp(((gmStringObject*)GM_MOBJECT(&machine, emptyRead.m_value.m_ref))->GetString(), "") != 0)
            status = 1;
        auto readError = [&]() {
            const gmVariable receiver = machine.GetGlobals()->Get(&machine, "f");
            return failed(callFunction(machine, machine.AllocFunctionObject(gm_fileReadAll),
                receiver, nullptr, 0, nullptr));
        };
        if (!execute(R"GM(
            if (!f.openForRead("text.dat") || f.write("ignored")!=1) { global ok=-13; }
        )GM") || !readError() ||
            readSave("text.dat") != std::optional<std::string>("alpha\nbeta")) status = 1;
        if (!execute("f.close();")) status = 1;
        std::string largeBytes(1024 * 1024 + 17, 'x');
        largeBytes[0] = '\0';
        largeBytes.back() = 'z';
        {
            std::ofstream output(root / "large.bin", std::ios::binary);
            output.write(largeBytes.data(), (std::streamsize)largeBytes.size());
        }
        if (!execute(R"GM(
            global copyResult=FILEHELPER_CopyFile("binary.dat",1,"copy.dat",0);
            FILEHELPER_CopyFile("missing.dat",1,"copy.dat",0);
            FILEHELPER_CopyFile("copy.dat",0,"copy.dat",0);
            FILEHELPER_CopyFile("large.bin",1,"large-copy.bin",0);
        )GM") || machine.GetGlobals()->Get(&machine, "copyResult").m_type != GM_NULL ||
            readSave("copy.dat") != std::optional<std::string>(std::string("a\0b", 3)) ||
            readSave("large-copy.bin") != std::optional<std::string>(largeBytes)) status = 1;
        g_memorySaves = true;
        if (!execute(R"GM(
            if (!f.openForWrite("memory.dat") || !f.write("one")) { global ok=-10; }
            f.close();
            if (!f.openForAppend("memory.dat") || !f.write("two")) { global ok=-11; }
            if (!f.openForRead("memory.dat") || f.readAll()!="onetwo") { global ok=-12; }
            f.close();
        )GM") || g_savedFiles["memory.dat"] != "onetwo" ||
            std::filesystem::exists(root / "memory.dat")) status = 1;
        if (!execute(R"GM(
            if (!f.openForRead("memory.dat") || f.write("ignored")!=1) { global ok=-14; }
        )GM") || !readError() || g_savedFiles["memory.dat"] != "onetwo") status = 1;
        g_savedFiles["truncate.dat"] = "prior";
        if (!execute(R"GM(
            if (!f.openForWrite("truncate.dat") || FILE_IsExists("truncate.dat",0)) {
                global ok=-15;
            }
            f.write("new");
            f.close();
        )GM") || g_savedFiles["truncate.dat"] != "new") status = 1;
        if (!execute(R"GM(
            FILEHELPER_CopyFile("binary.dat",1,"copy-memory.dat",0);
            FILEHELPER_CopyFile("copy-memory.dat",0,"copy-memory.dat",0);
        )GM") || g_savedFiles["copy-memory.dat"] != std::string("a\0b", 3) ||
            std::filesystem::exists(root / "copy-memory.dat")) status = 1;
        if (!execute(R"GM(
            if (FILEHELPER_LoadString("copy-memory.dat",0)!="a" ||
                FILEHELPER_EnsurePathExists("memory-only/new.dat",0)!=0) { global ok=-25; }
            global memoryListing=FILEHELPER_GetFileListing("",0);
            if (FILEHELPER_GetFileListing("missing",0).size!=0) { global ok=-27; }
        )GM") || std::filesystem::exists(root / "memory-only")) status = 1;
        const gmVariable memoryListing = machine.GetGlobals()->Get(&machine, "memoryListing");
        if (memoryListing.m_type != GM_TABLE ||
            fieldFloat((gmTableObject*)GM_MOBJECT(&machine, memoryListing.m_value.m_ref),
                &machine, "size", -1) != (float)g_savedFiles.size()) status = 1;
        g_saveServiceFlags = 4;
        if (!execute(R"GM(
            global payload="raw text, not JSON";
            if (SAVEDATA_AddCompressedString("custom/LongName.json.z",payload)!=1 ||
                SAVEDATA_AddString("odd-name.textlong","plain",0)!=1 ||
                SAVEDATA_AddCompressedString("short.xml.z","")!=1) { global ok=-16; }
            global payload="changed after queue";
        )GM") || g_legacySaveRequests.size() != 3 ||
            g_savedFiles.contains("LONGNAME.ZSN") ||
            g_saveRequests.size() != previousTicketCount) status = 1;
        if (!execute("if (SAVEDATA_SaveAll()!=1) { global ok=-17; }") ||
            !g_legacySaveRequests.empty() || g_legacySaveLocked || g_saveServiceFlags != 4 ||
            g_savedFiles["ODD_NAME.TEX"] != "plain" ||
            inflateSaveJson(g_savedFiles["LONGNAME.ZSN"]) !=
                std::optional<std::string>("raw text, not JSON") ||
            inflateSaveJson(g_savedFiles["SHORT.ZML"]) != std::optional<std::string>("")) status = 1;
        if (!execute(R"GM(
            if (SAVEDATA_AddCompressedString("same.json.z","compressed first")!=1 ||
                SAVEDATA_AddString("same.json.z","plain second")!=1 ||
                SAVEDATA_SaveAll()!=1) { global ok=-18; }
        )GM") || inflateSaveJson(g_savedFiles["SAME.ZSN"]) !=
            std::optional<std::string>("compressed first")) status = 1;
        g_legacySaveLocked = true;
        if (!execute(R"GM(
            if (SAVEDATA_AddString("blocked.dat","plain")!=0 ||
                SAVEDATA_AddCompressedString("blocked.dat","compressed")!=0 ||
                SAVEDATA_SaveAll()!=0) { global ok=-19; }
        )GM") || !g_legacySaveRequests.empty()) status = 1;
        g_legacySaveLocked = false;
        g_memorySaves = false;
        if (!execute(R"GM(
            if (SAVEDATA_AddCompressedString("disk.json.z","disk snapshot",1)!=1 ||
                SAVEDATA_SaveAll()!=1 || SAVEDATA_SaveAll()!=1) { global ok=-20; }
        )GM") || !readSave("DISK.ZSN") ||
            inflateSaveJson(*readSave("DISK.ZSN")) != std::optional<std::string>("disk snapshot"))
            status = 1;
        g_saveDirectory = root / "text.dat";
        if (!execute(R"GM(
            if (SAVEDATA_AddString("failed.dat","cannot write")!=1 ||
                SAVEDATA_SaveAll()!=1) { global ok=-21; }
        )GM") || !g_legacySaveRequests.empty() || g_legacySaveLocked) status = 1;
        g_saveDirectory = root;
        if (readSave("text.dat") != std::optional<std::string>("alpha\nbeta")) status = 1;
        {
            std::ofstream output(root / "RETAIL.GM");
            output << "protected";
        }
        std::filesystem::create_directory(root / "isolated");
        std::filesystem::create_symlink(root / "text.dat", root / "isolated" / "ESCAPE.DAT");
        g_saveDirectory = root / "isolated";
        if (!execute(R"GM(
            SAVEDATA_AddString("escape.dat","must not escape");
            SAVEDATA_SaveAll();
        )GM") || readSave("ESCAPE.DAT") != std::optional<std::string>("alpha\nbeta")) status = 1;
        g_saveDirectory = root;
        std::filesystem::create_directory(root / "DIR.DAT");
        if (!execute(R"GM(
            SAVEDATA_AddString("retail.gm","must not overwrite");
            SAVEDATA_AddString("dir.dat","cannot replace a directory");
            SAVEDATA_SaveAll();
        )GM") || readSave("RETAIL.GM") != std::optional<std::string>("protected") ||
            !std::filesystem::is_directory(root / "DIR.DAT")) status = 1;
        std::string incompressible(1024 * 1024, '\0');
        uint32_t random = 1;
        for (char& byte : incompressible) {
            random = random * 1664525 + 1013904223;
            byte = (char)(random >> 24);
        }
        if (compressSaveString(incompressible)) status = 1;
        for (const auto& entry : std::filesystem::directory_iterator(root))
            if (entry.path().filename().string().find(".tmp.") != std::string::npos) status = 1;
        const auto result = machine.GetGlobals()->Get(&machine, "ok");
        if (result.m_type != GM_INT || result.m_value.m_int != 1) {
            std::fprintf(stderr, "FILE contract failed: %d\n",
                result.m_type == GM_INT ? result.m_value.m_int : -99);
            for (const char* name : {"binaryRead", "saveRead", "missingRead", "ensureResult", "escapeResult"}) {
                const gmVariable value = machine.GetGlobals()->Get(&machine, name);
                if (value.m_type == GM_STRING)
                    std::fprintf(stderr, "%s=\"%s\"\n", name,
                        ((gmStringObject*)GM_MOBJECT(&machine, value.m_value.m_ref))->GetString());
                else std::fprintf(stderr, "%s: type=%d value=%d\n", name, value.m_type, value.m_value.m_int);
            }
            status = 1;
        }
    }
    g_saveDirectory = previousSaveDirectory;
    g_memorySaves = previousMemorySaves;
    g_savedFiles = previousSavedFiles;
    g_legacySaveRequests = previousLegacyRequests;
    g_legacySaveLocked = previousLegacyLock;
    g_saveServiceFlags = previousServiceFlags;
    g_vfs = previousVfs;
    for (const char* name : {"text.dat", "binary.dat", "collected.dat", "unsupported.dat", "retail.gm",
                           "game_data.psarc", "memory.dat", "truncate.dat", "DISK.ZSN", "RETAIL.GM"})
        std::filesystem::remove(root / name);
    for (const char* name : {"large.bin", "large-copy.bin", "copy.dat", "copy-memory.dat"})
        std::filesystem::remove(root / name);
    std::filesystem::remove(root / "isolated" / "ESCAPE.DAT");
    std::filesystem::remove(root / "isolated");
    std::filesystem::remove(root / "DIR.DAT");
    std::filesystem::remove(root / "nested" / "deep" / "empty.dat");
    std::filesystem::remove(root / "nested" / "deep");
    std::filesystem::remove(root / "nested");
    std::filesystem::remove(root / "listing" / "empty.dat");
    std::filesystem::remove(root / "listing" / "filled.bin");
    std::filesystem::remove(root / "listing" / "nested" / "hidden.dat");
    std::filesystem::remove(root / "listing" / "nested");
    std::filesystem::remove(root / "listing");
    std::filesystem::remove(root);
    return status;
}
