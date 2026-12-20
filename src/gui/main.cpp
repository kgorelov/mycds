#include <iostream>
#include <string>
#include <string_view>

#include "gui/app/gui_application.h"
#include "gui/eject_menu_state.h"

namespace {

void print_gui_usage(std::string_view prog) {
    std::cout << "Usage: " << prog << " [options] [device_or_image]\n\n"
              << "Options:\n"
              << "  --device <path>         Open physical CD drive (e.g. /dev/sr0)\n"
              << "  --image <path>          Open disc image (.cue or .toc)\n"
              << "  --track, -t <num>       Jump to track number on startup\n"
              << "  --seek, -s <time>       Seek to time (SS or MM:SS) within track (with -t) or from disc start\n"
              << "  --audio-driver <name>   Preferred SDL3 audio driver (e.g. pipewire, alsa, dummy)\n"
              << "  --stopped, --paused     Start in stopped state\n"
              << "  --help, -h              Show this help message\n";
}

} // namespace

int main(int argc, char* argv[]) {
    mycds::gui::GuiAppOptions options;

    for (int i = 1; i < argc; ++i) {
        const std::string_view arg(argv[i]);
        if (arg == "--help" || arg == "-h") {
            print_gui_usage(argc > 0 && argv[0] ? argv[0] : "mycds");
            return 0;
        }
        if (arg == "--stopped" || arg == "--paused") {
            options.force_stopped = true;
        } else if (arg == "--device" || arg == "--image") {
            if (i + 1 >= argc) {
                std::cerr << "Error: '" << arg << "' requires a path argument.\n";
                return 1;
            }
            options.cli_source_is_device = (arg == "--device");
            options.cli_source_type_explicit = true;
            options.cli_source_path = argv[++i];
        } else if (arg == "--track" || arg == "-t") {
            if (i + 1 >= argc) {
                std::cerr << "Error: '" << arg << "' requires a track number.\n";
                return 1;
            }
            try {
                std::size_t idx = 0;
                const std::string val_str(argv[++i]);
                const int trk = std::stoi(val_str, &idx);
                if (idx != val_str.size() || trk < 1) {
                    std::cerr << "Error: Invalid track number '" << val_str << "'.\n";
                    return 1;
                }
                options.cli_track = trk;
            } catch (...) {
                std::cerr << "Error: Invalid track number.\n";
                return 1;
            }
        } else if (arg == "--seek" || arg == "-s") {
            if (i + 1 >= argc) {
                std::cerr << "Error: '" << arg << "' requires a time argument.\n";
                return 1;
            }
            const std::string_view val_sv(argv[++i]);
            const auto parsed = mycds::gui::parse_seek_time_seconds(val_sv);
            if (!parsed.has_value()) {
                std::cerr << "Error: Invalid seek time '" << val_sv
                          << "' (expected seconds or MM:SS).\n";
                return 1;
            }
            options.cli_seek_seconds = *parsed;
        } else if (arg == "--audio-driver") {
            if (i + 1 >= argc) {
                std::cerr << "Error: '--audio-driver' requires a driver name.\n";
                return 1;
            }
            options.audio_driver = argv[++i];
        } else if (!arg.empty() && arg[0] != '-') {
            options.cli_source_path = std::string(arg);
            options.cli_source_type_explicit = false;
        } else {
            std::cerr << "Error: Unknown argument '" << arg << "'.\n";
            print_gui_usage(argc > 0 && argv[0] ? argv[0] : "mycds");
            return 1;
        }
    }

    mycds::gui::GuiApplication app(std::move(options));
    return app.run();
}
