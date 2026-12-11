// ss_assets: Sound Shapes asset tools. See pc/docs/formats/README.md.
#include "common.hpp"

#include <cstdio>
#include <cstring>

namespace {

const char* kUsage =
    "usage: ss_assets <command> <action> [options]\n"
    "\n"
    "Commands:\n"
    "  fsa info|export|import|roundtrip   animation containers and BCI frames\n"
    "  palette export|show                colours.dat schemes as .gpl/.ase/.json\n"
    "  audio info|decode|encode|normalize WAV and PS-ADPCM VAG samples\n"
    "  level unpack|pack|validate         .json.z levels\n"
    "  psarc list|extract|pack            PSARC archives\n"
    "  instrument new|menu                new note-block instruments for an --assets overlay\n"
    "\n"
    "Archive options (any command that reads game files):\n"
    "  --psarc PATH    base game_data.psarc (default: $SS_PSARC or gamedata/NPUA80543/USRDIR)\n"
    "  --patch PATH    patch archive, repeatable (default: every patch_data<N>.psarc beside the base)\n"
    "  --assets DIR    overlay directory, as for gm_run (repeatable)\n"
    "Input paths are read from disk when the file exists, otherwise from the archives.\n"
    "\n"
    "Run 'ss_assets <command>' for that command's actions and options.\n";

}  // namespace

int main(int argc, char** argv) {
    if (argc < 2 || !std::strcmp(argv[1], "-h") || !std::strcmp(argv[1], "--help") ||
        !std::strcmp(argv[1], "help")) {
        std::fputs(kUsage, argc < 2 ? stderr : stdout);
        return argc < 2 ? 1 : 0;
    }
    const std::string command = argv[1];
    std::vector<std::string> args(argv + 2, argv + argc);
    if (command == "fsa") return ss::cmdFsa(args);
    if (command == "palette") return ss::cmdPalette(args);
    if (command == "audio") return ss::cmdAudio(args);
    if (command == "level") return ss::cmdLevel(args);
    if (command == "psarc") return ss::cmdPsarc(args);
    if (command == "instrument") return ss::cmdInstrument(args);
    std::fprintf(stderr, "ss_assets: unknown command '%s'\n\n%s", command.c_str(), kUsage);
    return 1;
}
