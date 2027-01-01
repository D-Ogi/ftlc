// MIT License, see LICENSE

// Use the compiler's own response file and option parsers. Keep the standalone
// entry point read-only: no compiler subcommands, linking, codegen or fix-its.
static int check_main(int argc, char** argv) {
    using namespace Ftl;
    if (argc == 1 || (argc == 2 && (StringView(argv[1]) == "--help" || StringView(argv[1]) == "-h"))) {
        std::puts("ftlc-logic [options] file.c|file.cpp ...\n"
                  "Check C and C++ translation units for contradictory, tautological or shadowed tests.\n"
                  "  -I path  -isystem path  -iquote path  -include file  -Dname[=value]  -Uname\n"
                  "  -std=...  -x c|c++  -O0..3  -march=...  @options.rsp\n"
                  "  --diagnostics-format=json  --color=never  -Werror=plugin-logic  --plugins  --version");
        return argc == 1 ? 2 : 0;
    }
    char syntax[] = "-fsyntax-only";
    Vec<char*> args{argv[0], syntax};
    for (int i = 1; i < argc; ++i) {
        StringView a(argv[i]);
        if (a.starts_with('-') && !(a.starts_with("-x") || a == "-include" || a.starts_with("-I")
            || a.starts_with("-isystem") || a.starts_with("-iquote") || a.starts_with("-D")
            || a.starts_with("-U") || a.starts_with("-std=") || a.starts_with("-march=")
            || a == "-O0" || a == "-O1" || a == "-O2" || a == "-O3" || a == "-Os" || a == "-Oz"
            || a.starts_with("-ffp-contract=") || a.starts_with("-mtune=") || a == "-j1"
            || a == "-Werror" || a == "-Werror=plugin-logic"
            || a == "-Wno-plugin-logic" || a == "-Wno-duplicated-cond" || a == "-Wduplicated-cond"
            || a == "--diagnostics-format=json" || a.starts_with("--color=")
            || (argc == 2 && (a == "--plugins" || a == "--version"))))
            option_error("'%s': unsupported checker option (see --help)", argv[i]);
        args.push_back(argv[i]);
        if (takes_value(a)) {
            if (++i == argc) option_error("'%s': missing value", argv[i - 1]);
            args.push_back(argv[i]);
        }
    }
    args.push_back(nullptr);
    Options opt = parse_args(int(args.size() - 1), args.data());
    if (opt.inputs.size() > 1) {
        // The front end has process-local state. Windows has no fork, so run
        // this same checker per input, preserving positional -x and all options.
        int status = 0;
        for (const char* in : opt.inputs) {
            Vec<String> av{"/proc/self/exe"};
            for (int i = 1; i < argc; ++i) {
                if (argv[i][0] != '-' && argv[i] != in) continue;
                av.push_back(argv[i]);
                if (takes_value(argv[i])) av.push_back(argv[++i]);
            }
            int rc = Run::exit_status(Run::spawn(av, -1, -1, -1, 0));
            if (rc == 127) option_error("cannot start the checker for '%s'", in);
            status = max(status, rc);
        }
        return status;
    }
    // Validate each input in its own process. An unsupported extension must
    // not prevent checks on the other translation units.
    StringView f(opt.inputs[0]);
    bool source = f.ends_with(".c") || f.ends_with(".cpp") || f.ends_with(".cc") || f.ends_with(".cxx")
        || f.ends_with(".C") || f.ends_with(".i") || f.ends_with(".ii") || f.ends_with(".c++")
        || f.ends_with(".h") || f.ends_with(".hpp") || f.ends_with(".hh") || f.ends_with(".hxx");
    if ((!source && opt.input_langs[0] == Options::Lang::ByExtension) || is_object_path(f)
        || input_lang(opt, f) >= Options::Lang::Asm)
        option_error("'%s': expected C or C++ source (use -x for other extensions)", opt.inputs[0]);
    opt.coff = win64_objects;
    catch_crashes(opt.inputs);
    return compile_main(opt);
}
