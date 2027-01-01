// MIT License, see LICENSE
// Win64 x64 Relocatable COFF (.obj) & BigObj emitter
// Included inside namespace Ftl::Backend from os/linux/elf.cpp

#pragma once

namespace Coff {

constexpr u16 MachineAMD64 = 0x8664;
constexpr u16 RelAddr64 = 1;
constexpr u16 RelRel32 = 4;
constexpr u16 RelSecRel = 11;

constexpr u32 ScnCntCode = 0x00000020;
constexpr u32 ScnCntInitData = 0x00000040;
constexpr u32 ScnCntUninitData = 0x00000080;
constexpr u32 ScnLnkInfo = 0x00000200;
constexpr u32 ScnLnkRemove = 0x00000800;
constexpr u32 ScnLnkComdat = 0x00001000;
constexpr u32 ScnLnkNrelocOvfl = 0x01000000;
constexpr u32 ScnMemExecute = 0x20000000;
constexpr u32 ScnMemRead = 0x40000000;
constexpr u32 ScnMemWrite = 0x80000000;

constexpr u8 SymClassExternal = 2;
constexpr u8 SymClassStatic = 3;
constexpr u8 ComdatSelectAny = 2;
constexpr u8 ComdatSelectAssociative = 5;

inline u32 align_flag(u32 a) {
    if (a <= 1) return 1u << 20;
    if (a > 8192) a = 8192;
    u32 lg = 0;
    while ((1u << lg) < a) ++lg;
    return (lg + 1u) << 20;
}

struct CoffReloc {
    u32 vaddr;
    u32 sym_idx;
    u16 type;
};

struct CoffSection {
    String name;
    Vec<u8> data;
    u32 virtual_size = 0; // used for .bss
    u32 flags = 0;
    bool is_bss = false;
    bool is_comdat = false;
    u32 sec_sym_idx = 0;
    Vec<CoffReloc> relocs;
};

struct CoffSymbol {
    String name;
    u32 value = 0;
    i32 section = 0; // 1-based; 0 = UNDEFINED
    u16 type = 0;    // 0x20 for function
    u8 storage = SymClassExternal;
    bool has_sec_aux = false;
    u32 aux_len = 0;
    u16 aux_nrelocs = 0;
    u8 aux_selection = 0;
    u32 aux_assoc_sec = 0;
};

struct CoffBuilder {
    Vec<CoffSection> sections;
    Vec<CoffSymbol> symbols;
    u32 total_sym_entries = 0;

    u32 add_section(String name, u32 flags, bool is_bss = false, bool is_comdat = false) {
        u32 idx = u32(sections.size()) + 1; // 1-based
        CoffSection s;
        s.name = std::move(name);
        s.flags = flags;
        s.is_bss = is_bss;
        s.is_comdat = is_comdat;
        sections.push_back(std::move(s));
        return idx;
    }

    u32 add_symbol(CoffSymbol sym) {
        u32 idx = total_sym_entries;
        total_sym_entries += sym.has_sec_aux ? 2u : 1u;
        symbols.push_back(std::move(sym));
        return idx;
    }

    u32 add_section_symbol(u32 sec_1based, u8 comdat_sel = 0, u32 assoc_sec = 0) {
        CoffSection& s = sections[sec_1based - 1];
        CoffSymbol sym;
        sym.name = s.name;
        sym.value = 0;
        sym.section = i32(sec_1based);
        sym.type = 0;
        sym.storage = SymClassStatic;
        sym.has_sec_aux = true;
        sym.aux_selection = comdat_sel ? comdat_sel : (s.is_comdat ? ComdatSelectAny : 0);
        sym.aux_assoc_sec = assoc_sec;
        u32 idx = add_symbol(std::move(sym));
        s.sec_sym_idx = idx;
        return idx;
    }

    String finish() {
        // Fill aux lengths & reloc counts on section symbols
        for (CoffSymbol& sym : symbols) {
            if (!sym.has_sec_aux || sym.section <= 0) continue;
            const CoffSection& s = sections[usize(sym.section - 1)];
            sym.aux_len = s.is_bss ? s.virtual_size : u32(s.data.size());
            sym.aux_nrelocs = s.relocs.size() >= 0xFFFF ? u16(0xFFFF) : u16(s.relocs.size());
        }

        const bool bigobj = sections.size() > 65200;
        const usize hdr_size = bigobj ? 56 : 20;
        const usize sym_size = bigobj ? 20 : 18;

        // Build string table
        String strtab(4, '\0');
        auto intern_str = [&](const String& s) -> u32 {
            u32 off = u32(strtab.size());
            strtab += s;
            strtab += '\0';
            return off;
        };

        // Precompute symbol string offsets
        Vec<u32> sym_str_off(symbols.size(), 0);
        for (usize i = 0; i < symbols.size(); ++i)
            if (symbols[i].name.size() > 8) sym_str_off[i] = intern_str(symbols[i].name);

        // Precompute section long names if >8 chars
        Vec<String> sec_short_names(sections.size());
        for (usize i = 0; i < sections.size(); ++i) {
            if (sections[i].name.size() <= 8) sec_short_names[i] = sections[i].name;
            else sec_short_names[i] = "/" + std::to_string(intern_str(sections[i].name));
        }

        u32 strtab_len = u32(strtab.size());
        std::memcpy(strtab.data(), &strtab_len, 4);

        // Layout file offsets
        usize off = hdr_size + sections.size() * 40;
        Vec<u32> raw_off(sections.size(), 0);
        Vec<u32> rel_off(sections.size(), 0);
        for (usize i = 0; i < sections.size(); ++i) {
            CoffSection& s = sections[i];
            if (!s.is_bss && !s.data.empty()) {
                off = (off + 3) & ~usize(3);
                raw_off[i] = u32(off);
                off += s.data.size();
            }
            if (!s.relocs.empty()) {
                off = (off + 3) & ~usize(3);
                rel_off[i] = u32(off);
                bool ovfl = s.relocs.size() >= 0xFFFF;
                if (ovfl) s.flags |= ScnLnkNrelocOvfl;
                off += (s.relocs.size() + (ovfl ? 1 : 0)) * 10;
            }
        }
        off = (off + 3) & ~usize(3);
        u32 symtab_off = u32(off);
        usize total_size = symtab_off + usize(total_sym_entries) * sym_size + strtab.size();

        String out;
        out.reserve(total_size);
        auto put = [&](auto... v) { (put_le(out, v), ...); };

        if (!bigobj) {
            put(MachineAMD64, u16(sections.size()), u32{0}, symtab_off, total_sym_entries, u16{0}, u16{0});
        } else {
            // ANON_OBJECT_HEADER_BIGOBJ
            static constexpr u8 bigobj_uuid[16] = {
                0xC7, 0xA1, 0xBA, 0xD1, 0xEE, 0xBA, 0xA9, 0x4B,
                0xAF, 0x20, 0xFA, 0xF6, 0x6A, 0xA4, 0xDC, 0xB8
            };
            put(u16{0}, u16{0xFFFF}, u16{2}, MachineAMD64, u32{0});
            out.append(reinterpret_cast<const char*>(bigobj_uuid), 16);
            put(u32{0}, u32{0}, u32{0}, u32{0}, u32(sections.size()), symtab_off, total_sym_entries);
        }

        // Section headers
        for (usize i = 0; i < sections.size(); ++i) {
            const CoffSection& s = sections[i];
            const String& nm = sec_short_names[i];
            out.append(nm.data(), min<usize>(nm.size(), 8));
            if (nm.size() < 8) out.append(8 - nm.size(), '\0');
            u32 raw_sz = s.is_bss ? s.virtual_size : u32(s.data.size());
            u16 nrel = s.relocs.size() >= 0xFFFF ? u16(0xFFFF) : u16(s.relocs.size());
            put(u32{0}, u32{0}, raw_sz, raw_off[i], rel_off[i], u32{0}, nrel, u16{0}, s.flags);
        }

        // Section raw data + relocations
        for (usize i = 0; i < sections.size(); ++i) {
            const CoffSection& s = sections[i];
            if (!s.is_bss && !s.data.empty()) {
                if (out.size() < raw_off[i]) out.append(raw_off[i] - out.size(), '\0');
                out.append(reinterpret_cast<const char*>(s.data.data()), s.data.size());
            }
            if (!s.relocs.empty()) {
                if (out.size() < rel_off[i]) out.append(rel_off[i] - out.size(), '\0');
                if (s.relocs.size() >= 0xFFFF) {
                    put(u32(s.relocs.size() + 1), u32{0}, u16{0});
                }
                for (const CoffReloc& r : s.relocs) put(r.vaddr, r.sym_idx, r.type);
            }
        }

        if (out.size() < symtab_off) out.append(symtab_off - out.size(), '\0');

        // Symbol table
        for (usize i = 0; i < symbols.size(); ++i) {
            const CoffSymbol& sym = symbols[i];
            if (sym.name.size() <= 8) {
                out.append(sym.name.data(), sym.name.size());
                out.append(8 - sym.name.size(), '\0');
            } else {
                put(u32{0}, sym_str_off[i]);
            }
            if (!bigobj) {
                put(sym.value, i16(sym.section), sym.type, sym.storage, u8(sym.has_sec_aux ? 1 : 0));
            } else {
                put(sym.value, i32(sym.section), sym.type, sym.storage, u8(sym.has_sec_aux ? 1 : 0));
            }
            if (sym.has_sec_aux) {
                u16 num_lo = u16(sym.aux_assoc_sec & 0xFFFF);
                u16 num_hi = u16(sym.aux_assoc_sec >> 16);
                put(sym.aux_len, sym.aux_nrelocs, u16{0}, u32{0}, num_lo, sym.aux_selection);
                if (bigobj) {
                    put(u8{0}, num_hi);
                    out.append(sym_size - 18, '\0');
                } else {
                    out.append(sym_size - 15, '\0');
                }
            }
        }

        out += strtab;
        return out;
    }
};

} // namespace Coff

void write_coff(const char* path, LinkImage& img, IR::Module& m) {
    using namespace Coff;
    CoffBuilder cb;

    // Determine live globals and strings.
    // All defined non-internal globals are live roots, plus anything referenced by code or other live globals.
    Vec<u8> glob_live(m.globals.size(), 0), str_live(m.strings.size(), 0);
    Vec<i32> work;
    auto mark_global = [&](i32 g) {
        if (g >= 0 && usize(g) < m.globals.size() && !glob_live[g]) {
            glob_live[g] = 1;
            work.push_back(g);
        }
    };
    for (usize i = 0; i < m.globals.size(); ++i) {
        const Global& g = m.globals[i];
        if (i32(i) == img.tcb) continue;
        if (!g.coff_internal && !g.coff_external_undef && (!g.coff_comdat || g.coff_force_emit)) mark_global(i32(i));
    }
    // Keep COMDAT globals targeted by associative dynamic initializers live even if the init body
    // does not reference the global's address (e.g. empty self-registering tag structs).
    for (const CoffFuncChunk& ch : img.coff_funcs) {
        if (ch.func && ch.func->coff_assoc_global >= 0) mark_global(ch.func->coff_assoc_global);
    }
    // Keep COMDAT globals explicitly requested via #pragma comment(linker, "/include:<sym>") live.
    if (!m.pragma_linker.empty()) {
        UnorderedSet<StringView> forced;
        for (const String& opt : m.pragma_linker) {
            StringView sv(opt);
            if (sv.size() > 9 && (sv.starts_with("/include:") || sv.starts_with("/INCLUDE:") || sv.starts_with("-include:"))) {
                StringView sym = sv.substr(9);
                if (sym.size() >= 2 && sym.front() == '"' && sym.back() == '"') sym = sym.substr(1, sym.size() - 2);
                forced.insert(sym);
            }
        }
        if (!forced.empty()) {
            for (usize i = 0; i < m.globals.size(); ++i) {
                const Global& g = m.globals[i];
                if (i32(i) == img.tcb || g.coff_external_undef) continue;
                StringView nm = !g.mangled.empty() ? StringView(g.mangled) : StringView(g.name);
                if (forced.contains(nm)) mark_global(i32(i));
            }
        }
    }
    for (const Reloc& r : img.relocs) {
        if (r.kind != RelocKind::Rel32 && r.kind != RelocKind::Abs32 && r.kind != RelocKind::TpOff32) continue;
        if (r.is_string) {
            if (r.index >= 0 && usize(r.index) < str_live.size()) str_live[r.index] = 1;
        } else {
            mark_global(r.index);
        }
    }
    while (!work.empty()) {
        i32 g = take_back(work);
        for (const auto& r : m.globals[g].relocs) {
            if (r.global_index >= 0) mark_global(r.global_index);
            else if (r.string_index >= 0) str_live[r.string_index] = 1;
        }
    }

    // Standard base sections
    u32 sec_text = cb.add_section(".text", ScnCntCode | align_flag(max<u32>(img.code_align, 16)) | ScnMemExecute | ScnMemRead);
    u32 sec_rdata = cb.add_section(".rdata", ScnCntInitData | align_flag(64) | ScnMemRead);
    u32 sec_data = cb.add_section(".data", ScnCntInitData | align_flag(64) | ScnMemRead | ScnMemWrite);
    u32 sec_bss = cb.add_section(".bss", ScnCntUninitData | align_flag(64) | ScnMemRead | ScnMemWrite, true);

    u32 sym_text_sec = cb.add_section_symbol(sec_text);
    u32 sym_rdata_sec = cb.add_section_symbol(sec_rdata);
    u32 sym_data_sec = cb.add_section_symbol(sec_data);
    u32 sym_bss_sec = cb.add_section_symbol(sec_bss);
    (void)sym_text_sec; (void)sym_data_sec; (void)sym_bss_sec;

    auto sym_name_of_fn = [](const Function* f) -> const String& {
        return !f->mangled.empty() ? f->mangled : f->name;
    };
    auto sym_name_of_glob = [](const Global& g) -> const String& {
        return !g.mangled.empty() ? g.mangled : g.name;
    };

    // Track per-function section, offset, and COFF symbol index
    UnorderedMap<const Function*, u32> fn_sym;
    UnorderedMap<const Function*, Pair<u32, u32>> fn_loc; // (sec_1based, offset)
    Vec<u32> chunk_sec(img.coff_funcs.size(), 0);
    Vec<u32> chunk_off(img.coff_funcs.size(), 0);
    Vec<Function*> global_inits;

    // 1. Place defined functions into .text or individual COMDAT .text$mn sections
    UnorderedMap<String, u32> comdat_fn_syms;
    for (usize ci = 0; ci < img.coff_funcs.size(); ++ci) {
        const CoffFuncChunk& ch = img.coff_funcs[ci];
        Function* f = ch.func;
        if (!f) continue;
        if (f->coff_comdat && !f->coff_internal) {
            const String& nm = sym_name_of_fn(f);
            if (auto it = comdat_fn_syms.find(nm); it != comdat_fn_syms.end()) {
                fn_sym[f] = it->second;
                continue;
            }
        }
        u32 align = max<u32>(ch.align, 16);
        u32 sec = sec_text;
        u32 off = 0;
        if (f->coff_comdat && !f->coff_internal) {
            sec = cb.add_section(".text$mn", ScnCntCode | align_flag(align) | ScnLnkComdat | ScnMemExecute | ScnMemRead, false, true);
            cb.add_section_symbol(sec);
            CoffSection& cs = cb.sections[sec - 1];
            cs.data.assign(img.code + ch.code_off, img.code + ch.code_off + ch.code_size);
            off = 0;
        } else {
            CoffSection& ts = cb.sections[sec_text - 1];
            while (ts.data.size() % align) ts.data.push_back(0xCC);
            off = u32(ts.data.size());
            ts.data.insert(ts.data.end(), img.code + ch.code_off, img.code + ch.code_off + ch.code_size);
        }
        chunk_sec[ci] = sec;
        chunk_off[ci] = off;
        fn_loc[f] = {sec, off + ch.entry_off};

        CoffSymbol s;
        s.name = sym_name_of_fn(f);
        s.value = off + ch.entry_off;
        s.section = i32(sec);
        s.type = 0x20;
        s.storage = f->coff_internal ? SymClassStatic : SymClassExternal;
        u32 sidx = cb.add_symbol(std::move(s));
        fn_sym[f] = sidx;
        if (f->coff_comdat && !f->coff_internal) comdat_fn_syms[sym_name_of_fn(f)] = sidx;
        if (f->coff_global_init || f->coff_assoc_global >= 0) global_inits.push_back(f);
    }

    // Helper to get/create COFF symbol for any function (including external undefined ones)
    auto normalize_undef_name = [](const String& raw) -> String {
        if (raw == "__ftl_win_op_new") return "??2@YAPEAX_K@Z";
        if (raw == "__ftl_win_op_del") return "??3@YAXPEAX@Z";
        if (raw == "__ftl_win_op_new_aligned") return "??2@YAPEAX_KW4align_val_t@std@@@Z";
        if (raw == "__ftl_win_op_del_aligned") return "??3@YAXPEAXW4align_val_t@std@@@Z";
        if (raw == "__ftl_win_op_new_arr") return "??_U@YAPEAX_K@Z";
        if (raw == "__ftl_win_op_del_arr") return "??_V@YAXPEAX@Z";
        if (raw == "__ftl_win_op_new_arr_aligned") return "??_U@YAPEAX_KW4align_val_t@std@@@Z";
        if (raw == "__ftl_win_op_del_arr_aligned") return "??_V@YAXPEAXW4align_val_t@std@@@Z";
        if (raw == "__ftl_pure_virtual") return "_purecall";
        for (StringView pre : {"__k32_", "__sync_", "__adv_", "__nt_", "__ws2_", "__bcr_"})
            if (StringView(raw).starts_with(pre)) return raw.substr(pre.size());
        return raw;
    };
    UnorderedMap<String, u32> undef_syms;
    auto get_undef_sym = [&](const String& raw_nm, u16 type) -> u32 {
        String nm = normalize_undef_name(raw_nm);
        auto it = undef_syms.find(nm);
        if (it != undef_syms.end()) return it->second;
        CoffSymbol s;
        s.name = nm;
        s.value = 0;
        s.section = 0; // IMAGE_SYM_UNDEFINED
        s.type = type;
        s.storage = SymClassExternal;
        u32 sidx = cb.add_symbol(std::move(s));
        undef_syms[nm] = sidx;
        return sidx;
    };
    auto get_fn_sym = [&](Function* f) -> u32 {
        auto it = fn_sym.find(f);
        if (it != fn_sym.end()) return it->second;
        u32 sidx = get_undef_sym(sym_name_of_fn(f), 0x20);
        fn_sym[f] = sidx;
        return sidx;
    };

    // 2. Place strings into .rdata (deduplicated)
    Vec<u32> str_off(m.strings.size(), 0);
    UnorderedMap<StringView, u32> str_pool;
    {
        CoffSection& rs = cb.sections[sec_rdata - 1];
        for (usize i = 0; i < m.strings.size(); ++i) {
            if (!str_live[i]) continue;
            auto [it, fresh] = str_pool.emplace(StringView(m.strings[i]), u32(rs.data.size()));
            str_off[i] = it->second;
            if (!fresh) continue;
            rs.data.insert(rs.data.end(), m.strings[i].begin(), m.strings[i].end());
            rs.data.push_back(0);
        }
    }

    // 3. Place globals into .rdata, .data, .bss, COMDAT sections, or external undefined symbols
    Vec<u8> ro_glob(m.globals.size(), 0);
    for (usize i = 0; i < m.globals.size(); ++i)
        ro_glob[i] = m.globals[i].readonly && !m.globals[i].zero && !m.globals[i].tls;
    for (i32 g : m.const_pool)
        if (g >= 0 && usize(g) < ro_glob.size()) ro_glob[g] = 1;

    Vec<u32> glob_sym(m.globals.size(), UINT32_MAX);
    Vec<u32> glob_sec(m.globals.size(), 0);
    Vec<u32> glob_off(m.globals.size(), 0);
    u32 sec_tls = 0;
    auto get_tls_sec = [&]() -> u32 {
        if (!sec_tls) {
            sec_tls = cb.add_section(".tls$", ScnCntInitData | align_flag(64) | ScnMemRead | ScnMemWrite);
            cb.add_section_symbol(sec_tls);
        }
        return sec_tls;
    };

    UnorderedMap<String, u32> comdat_glob_syms;
    for (usize i = 0; i < m.globals.size(); ++i) {
        if (!glob_live[i] || i32(i) == img.tcb) continue;
        const Global& g = m.globals[i];
        if (g.coff_external_undef) {
            glob_sym[i] = get_undef_sym(sym_name_of_glob(g), 0);
            continue;
        }
        u32 al = max<u32>(g.align, 1);
        bool is_ro = ro_glob[i] != 0;
        bool is_zero = g.zero;
        bool is_internal = g.coff_internal || g.name.empty() || g.name[0] == '.' || g.name.starts_with("__ftl_");
        if (g.coff_comdat && !is_internal) {
            const String& glob_name = sym_name_of_glob(g);
            if (auto it = comdat_glob_syms.find(glob_name); it != comdat_glob_syms.end()) {
                glob_sym[i] = it->second;
                continue;
            }
        }
        if (g.tls) {
            u32 sz = max<u32>(g.size, 1);
            if (g.coff_comdat && !is_internal) {
                u32 flags = ScnCntInitData | align_flag(al) | ScnLnkComdat | ScnMemRead | ScnMemWrite;
                u32 sec = cb.add_section(".tls$", flags, false, true);
                cb.add_section_symbol(sec);
                CoffSection& cs = cb.sections[sec - 1];
                if (is_zero) cs.data.assign(sz, 0);
                else {
                    cs.data = g.data;
                    if (cs.data.size() < sz) cs.data.resize(sz, 0);
                }
                glob_sec[i] = sec;
                glob_off[i] = 0;
                CoffSymbol s;
                s.name = sym_name_of_glob(g);
                s.value = 0;
                s.section = i32(sec);
                s.type = 0;
                s.storage = SymClassExternal;
                glob_sym[i] = cb.add_symbol(std::move(s));
                comdat_glob_syms[sym_name_of_glob(g)] = glob_sym[i];
            } else {
                u32 sec = get_tls_sec();
                CoffSection& ts = cb.sections[sec - 1];
                while (ts.data.size() % al) ts.data.push_back(0);
                glob_sec[i] = sec;
                glob_off[i] = u32(ts.data.size());
                if (is_zero) ts.data.resize(glob_off[i] + sz, 0);
                else {
                    ts.data.insert(ts.data.end(), g.data.begin(), g.data.end());
                    if (g.data.size() < sz) ts.data.resize(glob_off[i] + sz, 0);
                }
                CoffSymbol s;
                s.name = is_internal ? (".tls$" + std::to_string(i)) : sym_name_of_glob(g);
                s.value = glob_off[i];
                s.section = i32(sec);
                s.type = 0;
                s.storage = is_internal ? SymClassStatic : SymClassExternal;
                glob_sym[i] = cb.add_symbol(std::move(s));
            }
            continue;
        }
        if (g.coff_comdat && !is_internal) {
            u32 flags = is_zero
                ? (ScnCntInitData | align_flag(al) | ScnLnkComdat | ScnMemRead | ScnMemWrite)
                : is_ro
                    ? (ScnCntInitData | align_flag(al) | ScnLnkComdat | ScnMemRead)
                    : (ScnCntInitData | align_flag(al) | ScnLnkComdat | ScnMemRead | ScnMemWrite);
            String sname = is_ro ? ".rdata" : ".data";
            u32 sec = cb.add_section(std::move(sname), flags, false, true);
            cb.add_section_symbol(sec);
            CoffSection& cs = cb.sections[sec - 1];
            if (is_zero) cs.data.assign(max<u32>(g.size, 1), 0);
            else {
                cs.data = g.data;
                if (cs.data.size() < g.size) cs.data.resize(g.size, 0);
            }
            glob_sec[i] = sec;
            glob_off[i] = 0;
            CoffSymbol s;
            s.name = sym_name_of_glob(g);
            s.value = 0;
            s.section = i32(sec);
            s.type = 0;
            s.storage = SymClassExternal;
            glob_sym[i] = cb.add_symbol(std::move(s));
            comdat_glob_syms[sym_name_of_glob(g)] = glob_sym[i];
        } else if (is_zero) {
            CoffSection& bs = cb.sections[sec_bss - 1];
            bs.virtual_size = (bs.virtual_size + al - 1) / al * al;
            glob_sec[i] = sec_bss;
            glob_off[i] = bs.virtual_size;
            bs.virtual_size += max<u32>(g.size, 1);
            CoffSymbol s;
            s.name = is_internal ? (".bss$" + std::to_string(i)) : sym_name_of_glob(g);
            s.value = glob_off[i];
            s.section = i32(sec_bss);
            s.type = 0;
            s.storage = is_internal ? SymClassStatic : SymClassExternal;
            glob_sym[i] = cb.add_symbol(std::move(s));
        } else {
            u32 sec = is_ro ? sec_rdata : sec_data;
            CoffSection& ds = cb.sections[sec - 1];
            while (ds.data.size() % al) ds.data.push_back(0);
            glob_sec[i] = sec;
            glob_off[i] = u32(ds.data.size());
            ds.data.insert(ds.data.end(), g.data.begin(), g.data.end());
            if (g.data.size() < g.size) ds.data.resize(glob_off[i] + g.size, 0);
            CoffSymbol s;
            s.name = is_internal ? ((is_ro ? ".rd$" : ".da$") + std::to_string(i)) : sym_name_of_glob(g);
            s.value = glob_off[i];
            s.section = i32(sec);
            s.type = 0;
            s.storage = is_internal ? SymClassStatic : SymClassExternal;
            glob_sym[i] = cb.add_symbol(std::move(s));
        }
    }

    // 4. Emit relocations for global initializers (IMAGE_REL_AMD64_ADDR64)
    for (usize i = 0; i < m.globals.size(); ++i) {
        if (!glob_live[i] || i32(i) == img.tcb || glob_sec[i] == 0) continue;
        const Global& g = m.globals[i];
        if (g.coff_external_undef || g.zero || g.relocs.empty()) continue;
        CoffSection& ds = cb.sections[glob_sec[i] - 1];
        for (const Global::Reloc& r : g.relocs) {
            u32 at = glob_off[i] + r.offset;
            u32 target_sym = 0;
            u64 inline_addend = u64(r.addend);
            if (r.func) {
                target_sym = get_fn_sym(r.func);
            } else if (r.global_index >= 0) {
                target_sym = glob_sym[r.global_index];
            } else if (r.string_index >= 0) {
                target_sym = sym_rdata_sec;
                inline_addend += str_off[r.string_index];
            } else {
                continue;
            }
            std::memcpy(ds.data.data() + at, &inline_addend, 8);
            ds.relocs.push_back({at, target_sym, RelAddr64});
        }
    }

    // 5. Emit code relocations per function chunk
    for (usize ci = 0; ci < img.coff_funcs.size(); ++ci) {
        if (chunk_sec[ci] == 0) continue;
        const CoffFuncChunk& ch = img.coff_funcs[ci];
        CoffSection& cs = cb.sections[chunk_sec[ci] - 1];
        u32 base_off = chunk_off[ci];
        for (u32 ri = ch.reloc_begin; ri < ch.reloc_end; ++ri) {
            const Reloc& r = img.relocs[ri];
            u32 rel_at = base_off + (r.at - ch.code_off);
            if (r.kind == RelocKind::CallRel32 || r.kind == RelocKind::FuncRel32) {
                u32 target_sym = get_fn_sym(r.func);
                i32 addend = i32(r.addend);
                std::memcpy(cs.data.data() + rel_at, &addend, 4);
                cs.relocs.push_back({rel_at, target_sym, RelRel32});
            } else if (r.kind == RelocKind::CallRel32Off) {
                u32 target_sym = get_fn_sym(r.func);
                i32 addend = i32(r.addend);
                std::memcpy(cs.data.data() + rel_at, &addend, 4);
                cs.relocs.push_back({rel_at, target_sym, RelRel32});
            } else if (r.kind == RelocKind::Rel32) {
                u32 target_sym = 0;
                i64 addend = r.addend;
                if (r.is_string) {
                    target_sym = sym_rdata_sec;
                    addend += i64(str_off[r.index]);
                } else {
                    target_sym = glob_sym[r.index];
                }
                i32 add32 = i32(addend);
                std::memcpy(cs.data.data() + rel_at, &add32, 4);
                cs.relocs.push_back({rel_at, target_sym, RelRel32});
            } else if (r.kind == RelocKind::TlsIndex32) {
                u32 target_sym = get_undef_sym("_tls_index", 0);
                i32 add32 = 0;
                std::memcpy(cs.data.data() + rel_at, &add32, 4);
                cs.relocs.push_back({rel_at, target_sym, RelRel32});
            } else if (r.kind == RelocKind::TpOff32) {
                u32 target_sym = glob_sym[r.index];
                i32 add32 = i32(r.addend);
                std::memcpy(cs.data.data() + rel_at, &add32, 4);
                cs.relocs.push_back({rel_at, target_sym, RelSecRel});
            } else {
                fatal("internal: COFF emitter encountered unsupported relocation kind {}", u32(r.kind));
            }
        }
    }

    // 6. Emit .CRT$XCU section(s) for static global constructors (run by MSVC CRT before main())
    Vec<Function*> plain_inits, assoc_inits;
    for (Function* init_fn : global_inits) {
        i32 gi = init_fn->coff_assoc_global;
        if (gi >= 0 && usize(gi) < m.globals.size() && m.globals[gi].coff_comdat && !m.globals[gi].coff_internal)
            assoc_inits.push_back(init_fn);
        else
            plain_inits.push_back(init_fn);
    }
    if (!plain_inits.empty()) {
        u32 sec_xcu = cb.add_section(".CRT$XCU", ScnCntInitData | align_flag(8) | ScnMemRead);
        cb.add_section_symbol(sec_xcu);
        CoffSection& xs = cb.sections[sec_xcu - 1];
        for (Function* init_fn : plain_inits) {
            u32 at = u32(xs.data.size());
            xs.data.resize(at + 8, 0);
            xs.relocs.push_back({at, get_fn_sym(init_fn), RelAddr64});
        }
    }
    Vec<String> assoc_includes;
    for (Function* init_fn : assoc_inits) {
        i32 gi = init_fn->coff_assoc_global;
        if (gi < 0 || usize(gi) >= glob_sec.size() || glob_sec[gi] == 0) continue;
        u32 sec_axcu = cb.add_section(".CRT$XCU", ScnCntInitData | align_flag(8) | ScnLnkComdat | ScnMemRead, false, true);
        cb.add_section_symbol(sec_axcu, ComdatSelectAssociative, glob_sec[gi]);
        CoffSection& xs = cb.sections[sec_axcu - 1];
        xs.data.resize(8, 0);
        xs.relocs.push_back({0, get_fn_sym(init_fn), RelAddr64});
        // Prevent /OPT:REF from stripping unreferenced inline globals that have dynamic initializers
        assoc_includes.push_back(sym_name_of_glob(m.globals[gi]));
    }

    if (!m.pragma_libs.empty() || !m.pragma_linker.empty() || !assoc_includes.empty()) {
        String drectve;
        for (const String& lib : m.pragma_libs) {
            drectve += "/DEFAULTLIB:\"";
            drectve += lib;
            drectve += "\" ";
        }
        for (const String& opt : m.pragma_linker) {
            drectve += opt;
            drectve += ' ';
        }
        for (const String& sym : assoc_includes) {
            drectve += "/INCLUDE:\"";
            drectve += sym;
            drectve += "\" ";
        }
        u32 sec_dr = cb.add_section(".drectve", ScnLnkInfo | ScnLnkRemove);
        CoffSection& ds = cb.sections[sec_dr - 1];
        ds.data.assign(drectve.begin(), drectve.end());
    }

    String obj = cb.finish();
    write_output_file(path, {obj}, false);
}
