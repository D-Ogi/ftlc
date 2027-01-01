// MIT License, see LICENSE
// Generic x86-64 Relocatable ELF64 (.o) emitter with COMDAT SHT_GROUP & SHN_XINDEX support.
// Included inside namespace Ftl::Backend from os/linux/elf.cpp when !defined(FTL_OS_WINDOWS).

#pragma once

namespace ElfObj {

constexpr u16 EtRel = 1;
constexpr u16 EmX86_64 = 62;

constexpr u32 ShtNull = 0;
constexpr u32 ShtProgbits = 1;
constexpr u32 ShtSymtab = 2;
constexpr u32 ShtStrtab = 3;
constexpr u32 ShtRela = 4;
constexpr u32 ShtNobits = 8;
constexpr u32 ShtInitArray = 14;
constexpr u32 ShtGroup = 17;
constexpr u32 ShtSymtabShndx = 18;
constexpr u32 ShtLlvmDependentLibraries = 0x6fff4c04;

constexpr u64 ShfWrite = 0x1;
constexpr u64 ShfAlloc = 0x2;
constexpr u64 ShfExecinstr = 0x4;
constexpr u64 ShfMerge = 0x10;
constexpr u64 ShfStrings = 0x20;
constexpr u64 ShfInfoLink = 0x40;
constexpr u64 ShfGroup = 0x200;
constexpr u64 ShfTls = 0x400;

constexpr u32 GrpComdat = 1;

constexpr u8 StbLocal = 0;
constexpr u8 StbGlobal = 1;
constexpr u8 StbWeak = 2;

constexpr u8 SttNotype = 0;
constexpr u8 SttObject = 1;
constexpr u8 SttFunc = 2;
constexpr u8 SttSection = 3;
constexpr u8 SttTls = 6;

constexpr u8 StvDefault = 0;
constexpr u8 StvHidden = 2;

constexpr u16 ShnUndef = 0;
constexpr u16 ShnXindex = 0xFFFF;
constexpr u32 ShnLoreserve = 0xFF00;

constexpr u32 RX86_64_64 = 1;
constexpr u32 RX86_64_PC32 = 2;
constexpr u32 RX86_64_PLT32 = 4;
constexpr u32 RX86_64_TPOFF32 = 23;
constexpr u32 RX86_64_REX_GOTPCRELX = 42;

inline void put_le(String& out, auto v) {
    char b[sizeof v];
    std::memcpy(b, &v, sizeof v);
    out.append(b, sizeof v);
}

struct ElfReloc {
    u64 offset;
    u32 sym_idx;
    u32 type;
    i64 addend;
};

struct ElfSection {
    String name;
    u32 type = ShtProgbits;
    u64 flags = 0;
    u64 align = 1;
    u64 entsize = 0;
    u32 link = 0;
    u32 info = 0;
    bool is_group = false;
    u32 group_sig_sym = 0; // logical sym idx before sorting
    Vec<u8> data;
    u64 nobits_size = 0;
    u32 sec_sym_idx = 0;
    Vec<ElfReloc> relocs;
};

struct ElfSymbol {
    String name;
    u8 bind = StbGlobal;
    u8 type = SttNotype;
    u8 vis = StvDefault;
    u32 section = 0; // 0 = SHN_UNDEF
    u64 value = 0;
    u64 size = 0;
};

struct ElfBuilder {
    Vec<ElfSection> sections; // index 0 = SHT_NULL
    Vec<ElfSymbol> symbols;   // index 0 = STN_UNDEF
    u8 osabi = 0;

    ElfBuilder() {
        ElfSection null_sec;
        null_sec.type = ShtNull;
        sections.push_back(std::move(null_sec));
        ElfSymbol null_sym;
        null_sym.bind = StbLocal;
        symbols.push_back(std::move(null_sym));
    }

    u32 add_section(String name, u32 type, u64 flags, u64 align, u64 entsize = 0) {
        u32 idx = u32(sections.size());
        ElfSection s;
        s.name = std::move(name);
        s.type = type;
        s.flags = flags;
        s.align = max<u64>(align, 1);
        s.entsize = entsize;
        sections.push_back(std::move(s));
        return idx;
    }

    u32 add_symbol(ElfSymbol sym) {
        u32 idx = u32(symbols.size());
        symbols.push_back(std::move(sym));
        return idx;
    }

    u32 add_section_symbol(u32 sec_idx) {
        ElfSymbol sym;
        sym.bind = StbLocal;
        sym.type = SttSection;
        sym.vis = StvDefault;
        sym.section = sec_idx;
        u32 idx = add_symbol(std::move(sym));
        sections[sec_idx].sec_sym_idx = idx;
        return idx;
    }

    u32 add_comdat_group(u32 sig_sym_idx, const Vec<u32>& member_secs) {
        u32 gidx = add_section(".group", ShtGroup, 0, 4, 4);
        ElfSection& gs = sections[gidx];
        gs.is_group = true;
        gs.group_sig_sym = sig_sym_idx;
        auto push32 = [&](u32 v) {
            u8 b[4];
            std::memcpy(b, &v, 4);
            gs.data.insert(gs.data.end(), b, b + 4);
        };
        push32(GrpComdat);
        for (u32 m : member_secs) {
            sections[m].flags |= ShfGroup;
            push32(m);
        }
        return gidx;
    }

    String finish() {
        // 1. Add .rela.* sections for all sections that have relocations
        u32 base_nsecs = u32(sections.size());
        Vec<u32> rela_for(base_nsecs, 0);
        for (u32 i = 1; i < base_nsecs; ++i) {
            if (sections[i].relocs.empty()) continue;
            u32 ridx = add_section(".rela" + sections[i].name, ShtRela, ShfInfoLink, 8, 24);
            sections[ridx].info = i;
            rela_for[i] = ridx;
        }

        // 2. Add .note.GNU-stack, .symtab, optional .symtab_shndx, .strtab, .shstrtab
        add_section(".note.GNU-stack", ShtProgbits, 0, 1);

        // Partition symbols: 0 (null), then all STB_LOCAL, then all STB_GLOBAL/STB_WEAK
        Vec<u32> old_to_new(symbols.size(), 0);
        Vec<ElfSymbol> sorted;
        sorted.reserve(symbols.size());
        sorted.push_back(symbols[0]);
        for (u32 i = 1; i < symbols.size(); ++i) {
            if (symbols[i].bind == StbLocal) {
                old_to_new[i] = u32(sorted.size());
                sorted.push_back(symbols[i]);
            }
        }
        u32 first_non_local = u32(sorted.size());
        for (u32 i = 1; i < symbols.size(); ++i) {
            if (symbols[i].bind != StbLocal) {
                old_to_new[i] = u32(sorted.size());
                sorted.push_back(symbols[i]);
            }
        }

        // Check if we need SHN_XINDEX (.symtab_shndx)
        bool need_xindex = (sections.size() + 4) >= ShnLoreserve;
        u32 symtab_idx = add_section(".symtab", ShtSymtab, 0, 8, 24);
        u32 shndx_idx = need_xindex ? add_section(".symtab_shndx", ShtSymtabShndx, 0, 4, 4) : 0;
        u32 strtab_idx = add_section(".strtab", ShtStrtab, 0, 1);
        u32 shstrtab_idx = add_section(".shstrtab", ShtStrtab, 0, 1);

        sections[symtab_idx].link = strtab_idx;
        sections[symtab_idx].info = first_non_local;
        if (need_xindex) sections[shndx_idx].link = symtab_idx;

        // Wire .group and .rela.* links + remap symbol indices
        for (u32 i = 1; i < sections.size(); ++i) {
            if (sections[i].is_group) {
                sections[i].link = symtab_idx;
                sections[i].info = old_to_new[sections[i].group_sig_sym];
            } else if (sections[i].type == ShtRela) {
                sections[i].link = symtab_idx;
                u32 target = sections[i].info;
                Vec<u8>& buf = sections[i].data;
                buf.reserve(sections[target].relocs.size() * 24);
                for (const ElfReloc& r : sections[target].relocs) {
                    u32 nsym = old_to_new[r.sym_idx];
                    u64 r_info = (u64(nsym) << 32) | u64(r.type);
                    u8 rec[24];
                    std::memcpy(rec + 0, &r.offset, 8);
                    std::memcpy(rec + 8, &r_info, 8);
                    std::memcpy(rec + 16, &r.addend, 8);
                    buf.insert(buf.end(), rec, rec + 24);
                }
            }
        }

        // Build .strtab and .symtab (+ optional .symtab_shndx)
        String strtab(1, '\0');
        UnorderedMap<StringView, u32> str_intern;
        auto intern_str = [&](const String& s) -> u32 {
            if (s.empty()) return 0;
            u32 off = u32(strtab.size());
            strtab += s;
            strtab += '\0';
            return off;
        };
        Vec<u8>& sym_data = sections[symtab_idx].data;
        sym_data.reserve(sorted.size() * 24);
        Vec<u8>* xndx_data = need_xindex ? &sections[shndx_idx].data : nullptr;
        if (xndx_data) xndx_data->reserve(sorted.size() * 4);

        for (const ElfSymbol& s : sorted) {
            u32 st_name = intern_str(s.name);
            u8 st_info = u8((s.bind << 4) | (s.type & 0xF));
            u8 st_other = s.vis;
            u16 st_shndx = (s.section >= ShnLoreserve) ? ShnXindex : u16(s.section);
            u8 rec[24];
            std::memcpy(rec + 0, &st_name, 4);
            rec[4] = st_info;
            rec[5] = st_other;
            std::memcpy(rec + 6, &st_shndx, 2);
            std::memcpy(rec + 8, &s.value, 8);
            std::memcpy(rec + 16, &s.size, 8);
            sym_data.insert(sym_data.end(), rec, rec + 24);
            if (xndx_data) {
                u32 xval = (s.section >= ShnLoreserve) ? s.section : 0;
                u8 xb[4];
                std::memcpy(xb, &xval, 4);
                xndx_data->insert(xndx_data->end(), xb, xb + 4);
            }
        }
        sections[strtab_idx].data.assign(strtab.begin(), strtab.end());

        // Build .shstrtab
        String shstr(1, '\0');
        Vec<u32> sh_name_off(sections.size(), 0);
        for (u32 i = 1; i < sections.size(); ++i) {
            sh_name_off[i] = u32(shstr.size());
            shstr += sections[i].name;
            shstr += '\0';
        }
        sections[shstrtab_idx].data.assign(shstr.begin(), shstr.end());

        // Layout file offsets
        u64 off = 64; // ELF64 header
        Vec<u64> sec_off(sections.size(), 0);
        for (u32 i = 1; i < sections.size(); ++i) {
            const ElfSection& s = sections[i];
            if (s.type == ShtNobits) {
                sec_off[i] = off;
                continue;
            }
            u64 al = max<u64>(s.align, 1);
            if (al > 64) al = 64;
            off = (off + al - 1) & ~(al - 1);
            sec_off[i] = off;
            off += s.data.size();
        }
        off = (off + 7) & ~u64(7);
        u64 shdr_off = off;
        u64 total_size = shdr_off + u64(sections.size()) * 64;

        String out;
        out.reserve(usize(total_size));
        auto put = [&](auto... v) { (put_le(out, v), ...); };

        // ELF64 header
        u8 ident[16] = {0x7F, 'E', 'L', 'F', 2, 1, 1, osabi, 0, 0, 0, 0, 0, 0, 0, 0};
        out.append(reinterpret_cast<const char*>(ident), 16);
        u16 e_shnum = sections.size() >= ShnLoreserve ? u16(0) : u16(sections.size());
        u16 e_shstrndx = shstrtab_idx >= ShnLoreserve ? ShnXindex : u16(shstrtab_idx);
        put(EtRel, EmX86_64, u32{1}, u64{0}, u64{0}, shdr_off, u32{0}, u16{64}, u16{0}, u16{0}, u16{64}, e_shnum, e_shstrndx);

        // Section contents
        for (u32 i = 1; i < sections.size(); ++i) {
            const ElfSection& s = sections[i];
            if (s.type == ShtNobits || s.data.empty()) continue;
            if (out.size() < sec_off[i]) out.append(usize(sec_off[i]) - out.size(), '\0');
            out.append(reinterpret_cast<const char*>(s.data.data()), s.data.size());
        }
        if (out.size() < shdr_off) out.append(usize(shdr_off) - out.size(), '\0');

        // Section headers
        for (u32 i = 0; i < sections.size(); ++i) {
            const ElfSection& s = sections[i];
            if (i == 0) {
                u64 sh0_size = sections.size() >= ShnLoreserve ? u64(sections.size()) : 0;
                u32 sh0_link = shstrtab_idx >= ShnLoreserve ? shstrtab_idx : 0;
                put(u32{0}, ShtNull, u64{0}, u64{0}, u64{0}, sh0_size, sh0_link, u32{0}, u64{0}, u64{0});
            } else {
                u64 sz = s.type == ShtNobits ? s.nobits_size : u64(s.data.size());
                put(sh_name_off[i], s.type, s.flags, u64{0}, sec_off[i], sz, s.link, s.info, s.align, s.entsize);
            }
        }
        return out;
    }
};

// If `mangled` is a complete constructor (C1E) or complete destructor (D1E), return the base (C2E/D2E) alias name.
inline String itanium_c2_d2_alias(const String& mangled) {
    if (mangled.size() < 6 || mangled[0] != '_' || mangled[1] != 'Z' || mangled[2] != 'N') return {};
    // Walk to matching closing 'E' of the nested name to find trailing C1E / D1E
    // Simple reliable scan: look for "C1E" or "D1E" at nested-name end (depth 1 -> 0).
    int depth = 1;
    usize i = 3;
    while (i < mangled.size() && depth > 0) {
        char c = mangled[i];
        if (c == 'I' || c == 'N' || c == 'F' || c == 'L') {
            if (c == 'I') ++depth;
            ++i;
        } else if (c == 'E') {
            --depth;
            if (depth == 0) {
                if (i >= 5 && (mangled[i - 2] == 'C' || mangled[i - 2] == 'D') && mangled[i - 1] == '1') {
                    String alias = mangled;
                    alias[i - 1] = '2';
                    return alias;
                }
                break;
            }
            ++i;
        } else if (c >= '0' && c <= '9') {
            usize len = 0;
            while (i < mangled.size() && mangled[i] >= '0' && mangled[i] <= '9') {
                len = len * 10 + usize(mangled[i] - '0');
                ++i;
            }
            i = min(mangled.size(), i + len);
        } else {
            ++i;
        }
    }
    return {};
}

} // namespace ElfObj

void write_elf_obj(const char* path, LinkImage& img, IR::Module& m) {
    using namespace ElfObj;
    ElfBuilder eb;
    eb.osabi = img.elf_osabi;
    const u8 def_vis = img.elf_vis_hidden ? StvHidden : StvDefault;

    // Determine live globals and strings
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
        if (!g.coff_internal && !g.coff_external_undef && (!g.coff_comdat || g.coff_force_emit))
            mark_global(i32(i));
    }
    for (const CoffFuncChunk& ch : img.coff_funcs) {
        if (ch.func && ch.func->coff_assoc_global >= 0) mark_global(ch.func->coff_assoc_global);
    }
    for (const Reloc& r : img.relocs) {
        if (r.kind != RelocKind::Rel32 && r.kind != RelocKind::Abs32 && r.kind != RelocKind::TpOff32
            && r.kind != RelocKind::GotPcRel32)
            continue;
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

    // Base sections (alignments grow to max alignment of placed objects)
    u32 sec_text = eb.add_section(".text", ShtProgbits, ShfAlloc | ShfExecinstr, 16);
    u32 sec_rodata = eb.add_section(".rodata", ShtProgbits, ShfAlloc, 1);
    u32 sec_data = eb.add_section(".data", ShtProgbits, ShfAlloc | ShfWrite, 1);
    u32 sec_bss = eb.add_section(".bss", ShtNobits, ShfAlloc | ShfWrite, 1);

    u32 sym_text_sec = eb.add_section_symbol(sec_text);
    u32 sym_rodata_sec = eb.add_section_symbol(sec_rodata);
    u32 sym_data_sec = eb.add_section_symbol(sec_data);
    u32 sym_bss_sec = eb.add_section_symbol(sec_bss);
    (void)sym_text_sec; (void)sym_data_sec; (void)sym_bss_sec;

    auto sym_name_of_fn = [](const Function* f) -> const String& {
        return !f->mangled.empty() ? f->mangled : f->name;
    };
    auto sym_name_of_glob = [](const Global& g) -> const String& {
        return !g.mangled.empty() ? g.mangled : g.name;
    };

    // 1. Place defined functions into .text or COMDAT .text.<sym> sections
    UnorderedMap<const Function*, u32> fn_sym;
    Vec<u32> chunk_sec(img.coff_funcs.size(), 0);
    Vec<u32> chunk_off(img.coff_funcs.size(), 0);
    Vec<Function*> global_inits;
    UnorderedMap<String, u32> comdat_fn_syms;
    UnorderedSet<String> defined_names;

    // Pre-index .rodata jump tables by chunk_idx (XOM-safe: tables never live in .text)
    Vec<Vec<u32>> chunk_jts(img.coff_funcs.size());
    for (u32 jti = 0; jti < img.coff_jtables.size(); ++jti) {
        u32 ci = img.coff_jtables[jti].chunk_idx;
        if (ci < chunk_jts.size()) chunk_jts[ci].push_back(jti);
    }

    for (usize ci = 0; ci < img.coff_funcs.size(); ++ci) {
        const CoffFuncChunk& ch = img.coff_funcs[ci];
        Function* f = ch.func;
        if (!f) continue;
        const String& nm = sym_name_of_fn(f);
        if (f->coff_comdat && !f->coff_internal) {
            if (auto it = comdat_fn_syms.find(nm); it != comdat_fn_syms.end()) {
                fn_sym[f] = it->second;
                continue;
            }
        }
        u32 align = max<u32>(ch.align, 16);
        bool is_comdat = f->coff_comdat && !f->coff_internal;
        // Emit every function in its own .text.<name> section (-ffunction-sections) so linker
        // --gc-sections and --icf can strip dead code and fold identical functions.
        u32 sec = eb.add_section(".text." + nm, ShtProgbits, ShfAlloc | ShfExecinstr, align);
        eb.add_section_symbol(sec);
        ElfSection& cs = eb.sections[sec];
        cs.data.assign(img.code + ch.code_off, img.code + ch.code_off + ch.code_size);
        u32 off = 0;
        chunk_sec[ci] = sec;
        chunk_off[ci] = off;

        ElfSymbol s;
        s.name = nm;
        s.bind = f->coff_internal ? StbLocal : (is_comdat ? StbWeak : StbGlobal);
        s.type = SttFunc;
        s.vis = (f->coff_internal || nm == "main") ? StvDefault : def_vis;
        s.section = sec;
        s.value = off + ch.entry_off;
        s.size = ch.code_size - ch.entry_off;
        u32 sidx = eb.add_symbol(std::move(s));
        fn_sym[f] = sidx;
        defined_names.insert(nm);

        Vec<u32> group_members{sec};
        if (!chunk_jts[ci].empty()) {
            u32 jt_sec = eb.add_section(".rodata.jt." + nm, ShtProgbits, ShfAlloc, 4);
            u32 jt_sym = eb.add_section_symbol(jt_sec);
            if (is_comdat) group_members.push_back(jt_sec);
            u32 fn_sec_sym = eb.sections[sec].sec_sym_idx;
            for (u32 jti : chunk_jts[ci]) {
                const CoffJumpTable& jt = img.coff_jtables[jti];
                ElfSection& jts = eb.sections[jt_sec];
                jts.align = max<u64>(jts.align, 4);
                while (jts.data.size() % 4) jts.data.push_back(0);
                u32 jt_off = u32(jts.data.size());
                jts.data.resize(usize(jt_off) + jt.targets.size() * 4, 0);
                for (usize j = 0; j < jt.targets.size(); ++j) {
                    jts.relocs.push_back({u64(jt_off) + u64(j) * 4, fn_sec_sym, RX86_64_PC32,
                                          i64(off + jt.targets[j]) + i64(j) * 4});
                }
                u64 lea_off = u64(off) + u64(jt.lea_rel_at);
                u32 zero32 = 0;
                std::memcpy(eb.sections[sec].data.data() + lea_off, &zero32, 4);
                eb.sections[sec].relocs.push_back({lea_off, jt_sym, RX86_64_PC32, i64(jt_off) - 4});
            }
        }

        if (is_comdat) {
            comdat_fn_syms[nm] = sidx;
            eb.add_comdat_group(sidx, group_members);
        }
        // Emit C2/D2 alias for defined C1/D1 constructors and destructors
        if (!f->coff_internal) {
            String alias = itanium_c2_d2_alias(nm);
            if (!alias.empty() && defined_names.insert(alias).second) {
                ElfSymbol as;
                as.name = std::move(alias);
                as.bind = is_comdat ? StbWeak : StbGlobal;
                as.type = SttFunc;
                as.vis = def_vis;
                as.section = sec;
                as.value = off + ch.entry_off;
                as.size = ch.code_size - ch.entry_off;
                eb.add_symbol(std::move(as));
            }
        }
        if (f->coff_global_init || f->coff_assoc_global >= 0) global_inits.push_back(f);
    }

    auto normalize_undef_name = [](const String& raw) -> String {
        if (raw == "__ftl_win_op_new") return "_Znwm";
        if (raw == "__ftl_win_op_del") return "_ZdlPv";
        if (raw == "__ftl_win_op_new_aligned") return "_ZnwmSt11align_val_t";
        if (raw == "__ftl_win_op_del_aligned") return "_ZdlPvSt11align_val_t";
        if (raw == "__ftl_win_op_new_arr") return "_Znam";
        if (raw == "__ftl_win_op_del_arr") return "_ZdaPv";
        if (raw == "__ftl_win_op_new_arr_aligned") return "_ZnamSt11align_val_t";
        if (raw == "__ftl_win_op_del_arr_aligned") return "_ZdaPvSt11align_val_t";
        if (raw == "__ftl_pure_virtual") return "__cxa_pure_virtual";
        return raw;
    };
    UnorderedMap<String, u32> undef_syms;
    auto get_undef_sym = [&](const String& raw_nm, u8 stype) -> u32 {
        String nm = normalize_undef_name(raw_nm);
        auto it = undef_syms.find(nm);
        if (it != undef_syms.end()) return it->second;
        ElfSymbol s;
        s.name = nm;
        s.bind = StbGlobal;
        s.type = stype;
        s.vis = StvDefault;
        s.section = ShnUndef;
        u32 sidx = eb.add_symbol(std::move(s));
        undef_syms[nm] = sidx;
        return sidx;
    };
    auto get_fn_sym = [&](Function* f) -> u32 {
        auto it = fn_sym.find(f);
        if (it != fn_sym.end()) return it->second;
        u32 sidx = get_undef_sym(sym_name_of_fn(f), SttNotype);
        fn_sym[f] = sidx;
        return sidx;
    };

    // 2. Place live strings into .rodata (deduplicated)
    Vec<u32> str_off(m.strings.size(), 0);
    UnorderedMap<StringView, u32> str_pool;
    {
        ElfSection& rs = eb.sections[sec_rodata];
        for (usize i = 0; i < m.strings.size(); ++i) {
            if (!str_live[i]) continue;
            auto [it, fresh] = str_pool.emplace(StringView(m.strings[i]), u32(rs.data.size()));
            str_off[i] = it->second;
            if (!fresh) continue;
            rs.data.insert(rs.data.end(), m.strings[i].begin(), m.strings[i].end());
            rs.data.push_back(0);
        }
    }

    // 3. Place globals into .rodata, .data, .bss, .tdata, .tbss, or COMDAT sections
    Vec<u8> ro_glob(m.globals.size(), 0);
    for (usize i = 0; i < m.globals.size(); ++i)
        ro_glob[i] = m.globals[i].readonly && !m.globals[i].zero && !m.globals[i].tls;
    for (i32 g : m.const_pool)
        if (g >= 0 && usize(g) < ro_glob.size()) ro_glob[g] = 1;

    Vec<u32> glob_sym(m.globals.size(), UINT32_MAX);
    Vec<u32> glob_sec(m.globals.size(), 0);
    Vec<u32> glob_off(m.globals.size(), 0);
    Vec<u32> glob_group_sec(m.globals.size(), 0);

    u32 sec_tdata = 0, sec_tbss = 0;
    auto get_tdata_sec = [&]() -> u32 {
        if (!sec_tdata) {
            sec_tdata = eb.add_section(".tdata", ShtProgbits, ShfAlloc | ShfWrite | ShfTls, 1);
            eb.add_section_symbol(sec_tdata);
        }
        return sec_tdata;
    };
    auto get_tbss_sec = [&]() -> u32 {
        if (!sec_tbss) {
            sec_tbss = eb.add_section(".tbss", ShtNobits, ShfAlloc | ShfWrite | ShfTls, 1);
            eb.add_section_symbol(sec_tbss);
        }
        return sec_tbss;
    };

    // Map associative initializers by global index so we can place them in the same COMDAT group
    UnorderedMap<i32, Vec<Function*>> assoc_init_map;
    Vec<Function*> plain_inits;
    for (Function* init_fn : global_inits) {
        i32 gi = init_fn->coff_assoc_global;
        if (gi >= 0 && usize(gi) < m.globals.size() && m.globals[gi].coff_comdat && !m.globals[gi].coff_internal)
            assoc_init_map[gi].push_back(init_fn);
        else
            plain_inits.push_back(init_fn);
    }

    UnorderedMap<String, u32> comdat_glob_syms;
    for (usize i = 0; i < m.globals.size(); ++i) {
        if (!glob_live[i] || i32(i) == img.tcb) continue;
        const Global& g = m.globals[i];
        if (g.coff_external_undef) {
            glob_sym[i] = get_undef_sym(sym_name_of_glob(g), g.tls ? SttTls : SttNotype);
            continue;
        }
        u32 al = max<u32>(g.align, 1);
        bool is_ro = ro_glob[i] != 0;
        bool is_zero = g.zero;
        bool is_internal = g.coff_internal
            || (g.mangled.empty() && (g.name.empty() || g.name[0] == '.' || g.name.starts_with("__ftl_")));
        bool is_comdat = g.coff_comdat && !is_internal;
        const String& glob_name = sym_name_of_glob(g);
        if (is_comdat) {
            if (auto it = comdat_glob_syms.find(glob_name); it != comdat_glob_syms.end()) {
                glob_sym[i] = it->second;
                continue;
            }
        }
        u32 sz = max<u32>(g.size, 1);
        // Relocatable read-only data (e.g. vtables with pointers) goes into .data.rel.ro when PIC/PIE
        bool has_relocs = !g.relocs.empty();
        if (g.tls) {
            if (is_comdat) {
                u32 stype = is_zero ? ShtNobits : ShtProgbits;
                String sname = (is_zero ? ".tbss." : ".tdata.") + glob_name;
                u32 sec = eb.add_section(std::move(sname), stype, ShfAlloc | ShfWrite | ShfTls, al);
                eb.add_section_symbol(sec);
                ElfSection& cs = eb.sections[sec];
                if (is_zero) cs.nobits_size = sz;
                else {
                    cs.data = g.data;
                    if (cs.data.size() < sz) cs.data.resize(sz, 0);
                }
                glob_sec[i] = sec;
                glob_off[i] = 0;
                ElfSymbol s;
                s.name = glob_name;
                s.bind = StbWeak;
                s.type = SttTls;
                s.vis = def_vis;
                s.section = sec;
                s.value = 0;
                s.size = sz;
                glob_sym[i] = eb.add_symbol(std::move(s));
                comdat_glob_syms[glob_name] = glob_sym[i];
                glob_group_sec[i] = eb.add_comdat_group(glob_sym[i], {sec});
            } else if (is_zero) {
                u32 sec = get_tbss_sec();
                ElfSection& bs = eb.sections[sec];
                bs.align = max<u64>(bs.align, al);
                bs.nobits_size = (bs.nobits_size + al - 1) & ~u64(al - 1);
                glob_sec[i] = sec;
                glob_off[i] = u32(bs.nobits_size);
                bs.nobits_size += sz;
                ElfSymbol s;
                s.name = is_internal ? (".Ltbss." + std::to_string(i)) : glob_name;
                s.bind = is_internal ? StbLocal : StbGlobal;
                s.type = SttTls;
                s.vis = is_internal ? StvDefault : def_vis;
                s.section = sec;
                s.value = glob_off[i];
                s.size = sz;
                glob_sym[i] = eb.add_symbol(std::move(s));
            } else {
                u32 sec = get_tdata_sec();
                ElfSection& ts = eb.sections[sec];
                ts.align = max<u64>(ts.align, al);
                while (ts.data.size() % al) ts.data.push_back(0);
                glob_sec[i] = sec;
                glob_off[i] = u32(ts.data.size());
                ts.data.insert(ts.data.end(), g.data.begin(), g.data.end());
                if (g.data.size() < sz) ts.data.resize(glob_off[i] + sz, 0);
                ElfSymbol s;
                s.name = is_internal ? (".Ltdata." + std::to_string(i)) : glob_name;
                s.bind = is_internal ? StbLocal : StbGlobal;
                s.type = SttTls;
                s.vis = is_internal ? StvDefault : def_vis;
                s.section = sec;
                s.value = glob_off[i];
                s.size = sz;
                glob_sym[i] = eb.add_symbol(std::move(s));
            }
            continue;
        }
        if (is_comdat) {
            bool ro_norel = is_ro && !has_relocs && !is_zero;
            u64 flags = ro_norel ? ShfAlloc : (ShfAlloc | ShfWrite);
            u32 stype = is_zero ? ShtNobits : ShtProgbits;
            String sname = is_zero ? (".bss." + glob_name)
                         : ro_norel ? (".rodata." + glob_name)
                         : (is_ro && has_relocs) ? (".data.rel.ro." + glob_name)
                                                 : (".data." + glob_name);
            u32 sec = eb.add_section(std::move(sname), stype, flags, al);
            eb.add_section_symbol(sec);
            ElfSection& cs = eb.sections[sec];
            if (is_zero) cs.nobits_size = sz;
            else {
                cs.data = g.data;
                if (cs.data.size() < sz) cs.data.resize(sz, 0);
            }
            glob_sec[i] = sec;
            glob_off[i] = 0;
            ElfSymbol s;
            s.name = glob_name;
            s.bind = StbWeak;
            s.type = SttObject;
            s.vis = def_vis;
            s.section = sec;
            s.value = 0;
            s.size = sz;
            glob_sym[i] = eb.add_symbol(std::move(s));
            comdat_glob_syms[glob_name] = glob_sym[i];

            Vec<u32> members{sec};
            if (auto ait = assoc_init_map.find(i32(i)); ait != assoc_init_map.end()) {
                u32 isec = img.elf_use_ctors
                    ? eb.add_section(".ctors", ShtProgbits, ShfAlloc | ShfWrite, 8)
                    : eb.add_section(".init_array", ShtInitArray, ShfAlloc | ShfWrite, 8, 8);
                ElfSection& xs = eb.sections[isec];
                for (Function* init_fn : ait->second) {
                    u64 at = xs.data.size();
                    xs.data.resize(usize(at + 8), 0);
                    xs.relocs.push_back({at, get_fn_sym(init_fn), RX86_64_64, 0});
                }
                members.push_back(isec);
            }
            glob_group_sec[i] = eb.add_comdat_group(glob_sym[i], members);
        } else if (is_zero) {
            ElfSection& bs = eb.sections[sec_bss];
            bs.align = max<u64>(bs.align, al);
            bs.nobits_size = (bs.nobits_size + al - 1) & ~u64(al - 1);
            glob_sec[i] = sec_bss;
            glob_off[i] = u32(bs.nobits_size);
            bs.nobits_size += sz;
            ElfSymbol s;
            s.name = is_internal ? (".Lbss." + std::to_string(i)) : glob_name;
            s.bind = is_internal ? StbLocal : StbGlobal;
            s.type = SttObject;
            s.vis = is_internal ? StvDefault : def_vis;
            s.section = sec_bss;
            s.value = glob_off[i];
            s.size = sz;
            glob_sym[i] = eb.add_symbol(std::move(s));
        } else {
            // Put read-only globals with relocations in .data (writable for dynamic/PIE relocation)
            u32 sec = (is_ro && !has_relocs) ? sec_rodata : sec_data;
            ElfSection& ds = eb.sections[sec];
            ds.align = max<u64>(ds.align, al);
            while (ds.data.size() % al) ds.data.push_back(0);
            glob_sec[i] = sec;
            glob_off[i] = u32(ds.data.size());
            ds.data.insert(ds.data.end(), g.data.begin(), g.data.end());
            if (g.data.size() < sz) ds.data.resize(glob_off[i] + sz, 0);
            ElfSymbol s;
            s.name = is_internal ? (((sec == sec_rodata) ? ".Lro." : ".Lda.") + std::to_string(i)) : glob_name;
            s.bind = is_internal ? StbLocal : StbGlobal;
            s.type = SttObject;
            s.vis = is_internal ? StvDefault : def_vis;
            s.section = sec;
            s.value = glob_off[i];
            s.size = sz;
            glob_sym[i] = eb.add_symbol(std::move(s));
        }
    }

    // 4. Emit relocations for global initializers (R_X86_64_64)
    for (usize i = 0; i < m.globals.size(); ++i) {
        if (!glob_live[i] || i32(i) == img.tcb || glob_sec[i] == 0) continue;
        const Global& g = m.globals[i];
        if (g.coff_external_undef || g.zero || g.relocs.empty()) continue;
        ElfSection& ds = eb.sections[glob_sec[i]];
        for (const Global::Reloc& r : g.relocs) {
            u64 at = u64(glob_off[i]) + r.offset;
            u32 target_sym = 0;
            i64 addend = r.addend;
            if (r.func) {
                target_sym = get_fn_sym(r.func);
            } else if (r.global_index >= 0) {
                target_sym = glob_sym[r.global_index];
            } else if (r.string_index >= 0) {
                target_sym = sym_rodata_sec;
                addend += i64(str_off[r.string_index]);
            } else {
                fatal("internal: ELF object emitter encountered unresolved relocation in global '{}'", sym_name_of_glob(g));
            }
            u64 zero64 = 0;
            std::memcpy(ds.data.data() + at, &zero64, 8);
            ds.relocs.push_back({at, target_sym, RX86_64_64, addend});
        }
    }

    // 5. Emit code relocations per function chunk
    for (usize ci = 0; ci < img.coff_funcs.size(); ++ci) {
        if (chunk_sec[ci] == 0) continue;
        const CoffFuncChunk& ch = img.coff_funcs[ci];
        ElfSection& cs = eb.sections[chunk_sec[ci]];
        u32 base_off = chunk_off[ci];
        for (u32 ri = ch.reloc_begin; ri < ch.reloc_end; ++ri) {
            const Reloc& r = img.relocs[ri];
            u64 rel_at = u64(base_off) + (r.at - ch.code_off);
            u32 zero32 = 0;
            std::memcpy(cs.data.data() + rel_at, &zero32, 4);
            if (r.kind == RelocKind::CallRel32 || r.kind == RelocKind::CallRel32Off) {
                u32 target_sym = get_fn_sym(r.func);
                cs.relocs.push_back({rel_at, target_sym, RX86_64_PLT32, r.addend - 4});
            } else if (r.kind == RelocKind::FuncRel32) {
                u32 target_sym = get_fn_sym(r.func);
                cs.relocs.push_back({rel_at, target_sym, RX86_64_PC32, r.addend - 4});
            } else if (r.kind == RelocKind::FuncGotPcRel32) {
                u32 target_sym = get_fn_sym(r.func);
                cs.relocs.push_back({rel_at, target_sym, RX86_64_REX_GOTPCRELX, -4});
            } else if (r.kind == RelocKind::GotPcRel32) {
                u32 target_sym = glob_sym[r.index];
                cs.relocs.push_back({rel_at, target_sym, RX86_64_REX_GOTPCRELX, -4});
            } else if (r.kind == RelocKind::Rel32) {
                u32 target_sym = 0;
                i64 addend = r.addend - 4;
                if (r.is_string) {
                    target_sym = sym_rodata_sec;
                    addend += i64(str_off[r.index]);
                } else {
                    target_sym = glob_sym[r.index];
                }
                cs.relocs.push_back({rel_at, target_sym, RX86_64_PC32, addend});
            } else if (r.kind == RelocKind::TpOff32) {
                u32 target_sym = glob_sym[r.index];
                cs.relocs.push_back({rel_at, target_sym, RX86_64_TPOFF32, r.addend});
            } else {
                fatal("internal: ELF object emitter encountered unsupported relocation kind {}", u32(r.kind));
            }
        }
    }

    // 6. Emit .ctors or .init_array for non-COMDAT static global constructors
    if (!plain_inits.empty()) {
        u32 sec_init = img.elf_use_ctors
            ? eb.add_section(".ctors", ShtProgbits, ShfAlloc | ShfWrite, 8)
            : eb.add_section(".init_array", ShtInitArray, ShfAlloc | ShfWrite, 8, 8);
        ElfSection& xs = eb.sections[sec_init];
        for (Function* init_fn : plain_inits) {
            u64 at = xs.data.size();
            xs.data.resize(usize(at + 8), 0);
            xs.relocs.push_back({at, get_fn_sym(init_fn), RX86_64_64, 0});
        }
    }

    // 7. Emit .deplibs (SHT_LLVM_DEPENDENT_LIBRARIES) for #pragma comment(lib, "...")
    if (!m.pragma_libs.empty()) {
        u32 sec_dep = eb.add_section(".deplibs", ShtLlvmDependentLibraries, ShfMerge | ShfStrings, 1, 1);
        ElfSection& ds = eb.sections[sec_dep];
        UnorderedSet<String> seen_libs;
        for (const String& lib : m.pragma_libs) {
            if (!lib.empty() && seen_libs.insert(lib).second) {
                ds.data.insert(ds.data.end(), lib.begin(), lib.end());
                ds.data.push_back(0);
            }
        }
    }

    String obj = eb.finish();
    write_output_file(path, {obj}, false);
}
