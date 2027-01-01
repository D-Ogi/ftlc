// MIT License, see LICENSE
// Standard Itanium C++ ABI Name Mangler for ELF targets.
// Included inside namespace Ftl from front/parser.cpp when !defined(FTL_ABI_WIN64).

#pragma once

namespace Ftl {

struct ItaniumMangler {
    const Parser& p;
    Vec<String> subs;
    bool record_subs = true;

    explicit ItaniumMangler(const Parser& parser, bool use_subs = true) : p(parser), record_subs(use_subs) {}

    static String format_sub(usize idx) {
        if (idx == 0) return "S_";
        usize v = idx - 1;
        char buf[16];
        int n = 0;
        do {
            usize d = v % 36;
            buf[n++] = d < 10 ? char('0' + d) : char('A' + (d - 10));
            v /= 36;
        } while (v > 0);
        String r = "S";
        for (int i = n - 1; i >= 0; --i) r.push_back(buf[i]);
        r.push_back('_');
        return r;
    }

    i32 find_sub(const String& key) const {
        if (!record_subs) return -1;
        for (usize i = 0; i < subs.size(); ++i)
            if (subs[i] == key) return i32(i);
        return -1;
    }

    void add_sub(const String& key) {
        if (!record_subs || key.empty()) return;
        for (const String& s : subs)
            if (s == key) return;
        subs.push_back(key);
    }

    static void append_source_name(StringView s, String& out) {
        out += std::to_string(s.size());
        out.append(s.data(), s.size());
    }

    static bool is_anon_ns(StringView sn) {
        return sn.empty() || sn.starts_with("(tu") || sn.starts_with("(anonymous");
    }

    static bool is_std_runtime_struct(const StructDef* sd, const TemplateDef* td) {
        if (!sd || sd->outer || sd->ns) return false;
        if (sd->fn_wrapper || sd->std_string || sd->std_vector || sd->str_view) return true;
        if (td && td->runtime) return true;
        StringView n = interner().name(sd->linkage_name ? sd->linkage_name : sd->name);
        if (n == "type_info" || n.starts_with("__")) return false;
        if (!sd->user_class) {
            if (n == "mutex" || n == "recursive_mutex" || n == "shared_mutex" || n == "condition_variable"
                || n == "timed_mutex" || n == "recursive_timed_mutex" || n == "shared_timed_mutex"
                || n == "condition_variable_any" || n == "once_flag" || n == "thread" || n == "jthread"
                || n == "stop_token" || n == "stop_source" || n == "latch" || n == "atomic_flag"
                || n == "exception" || n == "exception_ptr" || n == "runtime_error" || n == "logic_error"
                || n == "system_error" || n == "out_of_range" || n == "invalid_argument" || n == "length_error"
                || n == "error_code" || n == "error_condition" || n == "error_category"
                || n == "bad_alloc" || n == "bad_function_call" || n == "bad_weak_ptr" || n == "bad_optional_access"
                || n == "bad_variant_access" || n == "bad_any_cast" || n == "any" || n == "monostate"
                || n == "nullopt_t" || n == "in_place_t" || n == "nothrow_t"
                || n == "defer_lock_t" || n == "try_to_lock_t" || n == "adopt_lock_t")
                return true;
        }
        return false;
    }

    static const char* simd_vector_code(StringView sn) {
        if (sn == "__m128") return "Dv4_f";
        if (sn == "__m128i") return "Dv2_x";
        if (sn == "__m128d") return "Dv2_d";
        if (sn == "__m256") return "Dv8_f";
        if (sn == "__m256i") return "Dv4_x";
        if (sn == "__m256d") return "Dv4_d";
        if (sn == "__m512") return "Dv16_f";
        if (sn == "__m512i") return "Dv8_x";
        if (sn == "__m512d") return "Dv8_d";
        return nullptr;
    }

    struct ScopeItem {
        enum Kind : u8 { Ns, Struct, LocalFn } kind = Ns;
        StringView ns_name;
        const Type* cls = nullptr;
        const Func* fn = nullptr;
        bool is_std = false;
    };

    void collect_ns_chain(u32 ns, Vec<ScopeItem>& items, bool entity_in_std = false) const {
        bool need_std = entity_in_std;
        Vec<ScopeItem> rev;
        for (; ns; ns = p.nss_[ns].parent) {
            if (p.nss_[ns].in_std) need_std = true;
            StringView sn = p.nss_[ns].sym ? interner().name(p.nss_[ns].sym) : StringView();
            ScopeItem it;
            it.kind = ScopeItem::Ns;
            if (is_anon_ns(sn)) {
                it.ns_name = "_GLOBAL__N_1";
            } else {
                it.ns_name = sn;
                if (sn == "std" && p.nss_[ns].parent == 0) it.is_std = true;
            }
            rev.push_back(it);
        }
        if (need_std && (rev.empty() || !rev.back().is_std)) {
            ScopeItem s;
            s.kind = ScopeItem::Ns;
            s.ns_name = "std";
            s.is_std = true;
            items.push_back(s);
        }
        for (usize i = rev.size(); i-- > 0;) items.push_back(rev[i]);
    }

    void collect_struct_scopes(const Type* t, Vec<ScopeItem>& items) const {
        const StructDef* sd = t->sd;
        if (sd->fn_wrapper || t->is_string() || sd->str_view || t->is_vector()) {
            ScopeItem s;
            s.kind = ScopeItem::Ns;
            s.ns_name = "std";
            s.is_std = true;
            items.push_back(s);
            ScopeItem c;
            c.kind = ScopeItem::Struct;
            c.cls = t;
            items.push_back(c);
            return;
        }
        const TemplateDef* td = sd->tmpl ? sd->tmpl : sd->spec_of;
        if (sd->outer && sd->outer->sd) {
            collect_struct_scopes(sd->outer, items);
        } else if (sd->ns || sd->in_std) {
            collect_ns_chain(sd->ns, items, sd->in_std);
        } else if (is_std_runtime_struct(sd, td)) {
            ScopeItem s;
            s.kind = ScopeItem::Ns;
            s.ns_name = "std";
            s.is_std = true;
            items.push_back(s);
        }
        ScopeItem c;
        c.kind = ScopeItem::Struct;
        c.cls = t;
        items.push_back(c);
    }

    static StringView struct_base_name(const Type* t) {
        const StructDef* sd = t->sd;
        if (sd->fn_wrapper) return "function";
        if (t->is_string()) return "basic_string";
        if (sd->str_view) return "basic_string_view";
        if (t->is_vector()) return "vector";
        const TemplateDef* td = sd->tmpl ? sd->tmpl : sd->spec_of;
        if (td) {
            StringView base = interner().name(td->name);
            if (td->runtime && base == "__ftl_astring") return "basic_string";
            return base;
        }
        StringView n = interner().name(sd->linkage_name ? sd->linkage_name : sd->name);
        usize lt = n.find('<');
        if (lt != StringView::npos) n = n.substr(0, lt);
        usize cc = n.rfind("::");
        if (cc != StringView::npos) n = n.substr(cc + 2);
        return n;
    }

    void append_nttp_int(const Type* vty, i64 val, bool is_unsigned_hint, String& out) {
        out.push_back('L');
        bool is_bool = false, is_uns = is_unsigned_hint;
        if (vty) {
            const Type* u = vty->cv ? vty->unq : vty;
            is_bool = (u->kind == TypeKind::Bool);
            is_uns = u->is_unsigned();
            mangle_type(u, false, out);
        } else {
            out.push_back(is_uns ? 'j' : 'i');
        }
        if (is_bool) {
            out.push_back(val ? '1' : '0');
        } else if (!is_uns && val < 0) {
            out.push_back('n');
            u64 mag = u64(-(val + 1)) + 1;
            out += std::to_string(mag);
        } else {
            out += std::to_string(u64(val));
        }
        out.push_back('E');
    }

    void mangle_targ(const TArg& a, bool is_unsigned_param, String& out) {
        if (a.ty) {
            if (a.ty->kind == TypeKind::TParam && a.ty->pack && a.ty->count == Type::unknown_count) {
                for (Type* e : a.ty->params) {
                    if (e->ntv) {
                        append_nttp_int(nullptr, e->count, is_unsigned_param, out);
                    } else {
                        mangle_type(e, false, out);
                    }
                }
                return;
            }
            mangle_type(a.ty, false, out);
            return;
        }
        if (a.fn()) {
            out += "XadL";
            out += mangle_func_standalone(a.fn());
            out += "EE";
            return;
        }
        if (a.obj()) {
            out += "XadL";
            out += mangle_var_standalone(a.obj());
            out += "EE";
            return;
        }
        append_nttp_int(a.vty, a.value, is_unsigned_param, out);
    }

    void mangle_targs_list(const Vec<TArg>& args, const TemplateDef* td, String& out) {
        out.push_back('I');
        for (usize i = 0; i < args.size(); ++i) {
            bool uns = false;
            if (td && i < td->params.size() && td->params[i].type_pos) {
                Tok tk = p.toks_[td->params[i].type_pos].kind;
                uns = (tk == Tok::KwUnsigned || tk == Tok::KwBool);
            }
            mangle_targ(args[i], uns, out);
        }
        out.push_back('E');
    }

    void mangle_struct_targs(const Type* t, String& out) {
        const StructDef* sd = t->sd;
        if (sd->fn_wrapper && t->base && t->base->kind == TypeKind::Func) {
            out.push_back('I');
            mangle_type(t->base, false, out);
            out.push_back('E');
            return;
        }
        if (t->is_string()) {
            out += "IcSt11char_traitsIcESaIcEE";
            return;
        }
        if (sd->str_view) {
            out += "IcSt11char_traitsIcEE";
            return;
        }
        if (t->is_vector() && t->base) {
            out.push_back('I');
            mangle_type(t->base, false, out);
            out += "SaI";
            mangle_type(t->base, false, out);
            out += "EE";
            return;
        }
        const TemplateDef* td = sd->tmpl ? sd->tmpl : sd->spec_of;
        if (!td) return;
        const ThinVec<PlainPair<u32, TArg>>& pairs = sd->tmpl && sd->primary_args.empty() ? sd->bindings : sd->primary_args;
        out.push_back('I');
        for (usize i = 0; i < pairs.size(); ++i) {
            bool uns = false;
            for (const TParamDef& tp : td->params)
                if (tp.sym == pairs[i].first && tp.type_pos) {
                    Tok tk = p.toks_[tp.type_pos].kind;
                    uns = (tk == Tok::KwUnsigned || tk == Tok::KwBool);
                    break;
                }
            mangle_targ(pairs[i].second, uns, out);
        }
        out.push_back('E');
    }

    static bool struct_is_template(const Type* t) {
        const StructDef* sd = t->sd;
        return sd->fn_wrapper || t->is_string() || sd->str_view || t->is_vector() || sd->tmpl || sd->spec_of;
    }

    // Build canonical unsubstituted prefix string for a sequence of scope items [0..count)
    String canonical_scope_key(const Vec<ScopeItem>& items, usize count, bool include_last_targs = true) const {
        if (!record_subs) return {};
        ItaniumMangler canon(p, false);
        String key;
        for (usize i = 0; i < count; ++i) {
            const ScopeItem& it = items[i];
            if (it.kind == ScopeItem::Ns) {
                if (it.is_std && i == 0) key += "St";
                else append_source_name(it.ns_name, key);
            } else if (it.kind == ScopeItem::Struct) {
                const Type* ct = it.cls;
                StringView base = struct_base_name(ct);
                if (ct->sd->fn_wrapper && p.move_only_wrappers_.contains(const_cast<StructDef*>(ct->sd)))
                    base = "move_only_function";
                append_source_name(base, key);
                if (ct->sd->local_class) {
                    key += "__ftl_lc";
                    key += std::to_string(reinterpret_cast<uintptr_t>(ct->sd));
                }
                if (struct_is_template(ct) && (i + 1 < count || include_last_targs))
                    canon.mangle_struct_targs(ct, key);
            }
        }
        return key;
    }

    // Emit scope prefix items [0..count) inside an open N...E (or standalone if count==1 and !nested).
    // Returns true if we emitted anything.
    void emit_scope_prefix(const Vec<ScopeItem>& items, usize count, String& out) {
        if (count == 0) return;
        // Find longest prefix already in subs
        usize start = 0;
        if (record_subs) for (usize len = count; len >= 1; --len) {
            String key = canonical_scope_key(items, len, true);
            if (key == "St") {
                out += "St";
                start = len;
                break;
            }
            if (i32 idx = find_sub(key); idx >= 0) {
                out += format_sub(usize(idx));
                start = len;
                break;
            }
            // Also check template-prefix (without targs) on last item if template
            if (items[len - 1].kind == ScopeItem::Struct && struct_is_template(items[len - 1].cls)) {
                String tkey = canonical_scope_key(items, len, false);
                if (i32 tidx = find_sub(tkey); tidx >= 0) {
                    out += format_sub(usize(tidx));
                    mangle_struct_targs(items[len - 1].cls, out);
                    add_sub(key);
                    start = len;
                    break;
                }
            }
        }
        for (usize i = start; i < count; ++i) {
            const ScopeItem& it = items[i];
            if (it.kind == ScopeItem::Ns) {
                if (it.is_std && i == 0) {
                    out += "St";
                } else {
                    append_source_name(it.ns_name, out);
                    add_sub(canonical_scope_key(items, i + 1, true));
                }
            } else if (it.kind == ScopeItem::Struct) {
                const Type* ct = it.cls;
                StringView base = struct_base_name(ct);
                if (ct->sd->fn_wrapper && p.move_only_wrappers_.contains(const_cast<StructDef*>(ct->sd)))
                    base = "move_only_function";
                if (ct->sd->local_class) {
                    String ln(base);
                    ln += "__ftl_lc";
                    ln += std::to_string(reinterpret_cast<uintptr_t>(ct->sd));
                    append_source_name(ln, out);
                } else {
                    append_source_name(base, out);
                }
                if (struct_is_template(ct)) {
                    add_sub(canonical_scope_key(items, i + 1, false));
                    mangle_struct_targs(ct, out);
                }
                add_sub(canonical_scope_key(items, i + 1, true));
            }
        }
    }

    void mangle_struct_type(const Type* t, String& out) {
        const StructDef* sd = t->sd;
        StringView raw = interner().name(sd->linkage_name ? sd->linkage_name : sd->name);
        if (const char* vc = simd_vector_code(raw)) {
            String key(vc);
            if (i32 idx = find_sub(key); idx >= 0) {
                out += format_sub(usize(idx));
                return;
            }
            out += vc;
            add_sub(key);
            return;
        }
        if (t->is_string()) {
            out += "Ss";
            return;
        }
        Vec<ScopeItem> items;
        collect_struct_scopes(t, items);
        String full_key = canonical_scope_key(items, items.size(), true);
        if (i32 idx = find_sub(full_key); idx >= 0) {
            out += format_sub(usize(idx));
            return;
        }
        if (items.size() == 1) {
            emit_scope_prefix(items, 1, out);
        } else if (items.size() == 2 && items[0].is_std && !struct_is_template(t)) {
            out += "St";
            const ScopeItem& it = items[1];
            StringView base = struct_base_name(it.cls);
            append_source_name(base, out);
            add_sub(full_key);
        } else {
            out.push_back('N');
            emit_scope_prefix(items, items.size(), out);
            out.push_back('E');
        }
    }

    void mangle_enum_type(const Type* t, String& out) {
        const Parser::EnumDef* ed = p.enum_def(t);
        if (!ed || ed->anon || ed->key.empty()) {
            append_source_name("__unnamed_enum", out);
            return;
        }
        StringView key_sv = ed->key;
        if (usize h = key_sv.find('#'); h != StringView::npos) key_sv = key_sv.substr(0, h);
        usize cc = key_sv.rfind("::");
        StringView base = cc == StringView::npos ? key_sv : key_sv.substr(cc + 2);

        Vec<ScopeItem> scopes;
        if (ed->cls && ed->cls->sd) {
            collect_struct_scopes(ed->cls, scopes);
        } else if (ed->ns || ed->in_std) {
            collect_ns_chain(ed->ns, scopes, ed->in_std);
        } else if (ed->lib || (cc != StringView::npos && key_sv.substr(0, cc) == "std")) {
            ScopeItem s;
            s.kind = ScopeItem::Ns;
            s.ns_name = "std";
            s.is_std = true;
            scopes.push_back(s);
        }

        String full_key = canonical_scope_key(scopes, scopes.size(), true);
        append_source_name(base, full_key);
        if (i32 idx = find_sub(full_key); idx >= 0) {
            out += format_sub(usize(idx));
            return;
        }
        if (scopes.empty()) {
            append_source_name(base, out);
        } else if (scopes.size() == 1 && scopes[0].is_std) {
            out += "St";
            append_source_name(base, out);
        } else {
            out.push_back('N');
            emit_scope_prefix(scopes, scopes.size(), out);
            append_source_name(base, out);
            out.push_back('E');
        }
        add_sub(full_key);
    }

    String canonical_type_key(const Type* raw, bool for_param, u8 extra_cv = 0) const {
        if (!record_subs) return {};
        ItaniumMangler canon(p, false);
        String k;
        canon.mangle_type(raw, for_param, k, extra_cv);
        return k;
    }

    void mangle_func_type(const Type* fn, String& out) {
        String key = canonical_type_key(fn, false, 0);
        if (i32 idx = find_sub(key); idx >= 0) {
            out += format_sub(usize(idx));
            return;
        }
        out.push_back('F');
        Type* ret = fn->base;
        mangle_type(ret, false, out);
        if (fn->params.empty()) {
            out.push_back(fn->variadic ? 'z' : 'v');
        } else {
            for (const Type* pt : fn->params) mangle_type(pt, true, out);
            if (fn->variadic) out.push_back('z');
        }
        out.push_back('E');
        add_sub(key);
    }

    void mangle_type(const Type* raw, bool for_param, String& out, u8 extra_cv = 0) {
        const Type* t = raw;
        if (for_param && t->kind == TypeKind::Ref && t->copy_in) t = t->base;

        // Top-level CV on parameters is ignored in Itanium ABI!
        u8 cv = for_param ? 0 : t->cv;
        if (t->cv) t = t->unq;

        if (cv) {
            String key;
            if (cv & Type::cv_volatile) key.push_back('V');
            if (cv & Type::cv_const) key.push_back('K');
            key += canonical_type_key(t, false, 0);
            if (i32 idx = find_sub(key); idx >= 0) {
                out += format_sub(usize(idx));
                return;
            }
            if (cv & Type::cv_volatile) out.push_back('V');
            if (cv & Type::cv_const) out.push_back('K');
            mangle_type(t, false, out, 0);
            add_sub(key);
            return;
        }

        // Pointers
        if (t->kind == TypeKind::Ptr) {
            if (t->nullp) {
                out += "Dn";
                return;
            }
            if (t->mem_of && t->mem_of->is_struct() && t->base && t->base->kind == TypeKind::Func) {
                String key = canonical_type_key(t, false, extra_cv);
                if (i32 idx = find_sub(key); idx >= 0) {
                    out += format_sub(usize(idx));
                    return;
                }
                out.push_back('M');
                mangle_struct_type(t->mem_of, out);
                const Type* fn = t->base;
                u8 mcv = u8(t->pcv | (fn->fn_const ? 1 : 0) | (fn->fn_vol ? 2 : 0));
                if (mcv & 2) out.push_back('V');
                if (mcv & 1) out.push_back('K');
                out.push_back('F');
                mangle_type(fn->base, false, out);
                usize first = 1;
                if (first >= fn->params.size()) {
                    out.push_back(fn->variadic ? 'z' : 'v');
                } else {
                    for (usize i = first; i < fn->params.size(); ++i) mangle_type(fn->params[i], true, out);
                    if (fn->variadic) out.push_back('z');
                }
                out.push_back('E');
                add_sub(key);
                return;
            }
            u8 pcv = u8(t->pcv | t->base->cv | (t->const_pointee ? 1 : 0) | (t->base->vol ? 2 : 0));
            if (for_param && (extra_cv & Var::pointee_const)) pcv |= 1;
            const Type* pt = t->base->cv ? t->base->unq : t->base;
            const Type* qpt = pcv ? Types::qual(const_cast<Type*>(pt), pcv) : pt;

            String key = "P" + canonical_type_key(qpt, false, 0);
            if (i32 idx = find_sub(key); idx >= 0) {
                out += format_sub(usize(idx));
                return;
            }
            out.push_back('P');
            mangle_type(qpt, false, out, 0);
            add_sub(key);
            return;
        }

        // References
        if (t->kind == TypeKind::Ref) {
            u8 rcv = u8(t->pcv | t->base->cv | (t->base->vol ? 2 : 0));
            if (for_param && (extra_cv & Var::obj_const)) rcv |= 1;
            if (for_param && (extra_cv & Var::obj_vol)) rcv |= 2;
            const Type* pt = t->base->cv ? t->base->unq : t->base;
            const Type* qpt = rcv ? Types::qual(const_cast<Type*>(pt), rcv) : pt;
            char rc = t->rref ? 'O' : 'R';
            String key;
            key.push_back(rc);
            key += canonical_type_key(qpt, false, 0);
            if (i32 idx = find_sub(key); idx >= 0) {
                out += format_sub(usize(idx));
                return;
            }
            out.push_back(rc);
            mangle_type(qpt, false, out, 0);
            add_sub(key);
            return;
        }

        // Pointer to data member
        if (t->mem_of && t->mem_of->is_struct() && t->base) {
            String key = canonical_type_key(t, false, 0);
            if (i32 idx = find_sub(key); idx >= 0) {
                out += format_sub(usize(idx));
                return;
            }
            out.push_back('M');
            mangle_struct_type(t->mem_of, out);
            mangle_type(t->base, false, out, 0);
            add_sub(key);
            return;
        }

        // Arrays
        if (t->kind == TypeKind::Array) {
            if (for_param) {
                const Type* el = t->base;
                String key = "P" + canonical_type_key(el, false, 0);
                if (i32 idx = find_sub(key); idx >= 0) {
                    out += format_sub(usize(idx));
                    return;
                }
                out.push_back('P');
                mangle_type(el, false, out, 0);
                add_sub(key);
                return;
            }
            String key = canonical_type_key(t, false, 0);
            if (i32 idx = find_sub(key); idx >= 0) {
                out += format_sub(usize(idx));
                return;
            }
            out.push_back('A');
            if (t->count > 0) out += std::to_string(t->count);
            out.push_back('_');
            mangle_type(t->base, false, out, 0);
            add_sub(key);
            return;
        }

        // Function type
        if (t->kind == TypeKind::Func) {
            mangle_func_type(t, out);
            return;
        }

        // Enum
        if (t->is_enum) {
            mangle_enum_type(t, out);
            return;
        }

        // Struct / Class / Union
        if (t->kind == TypeKind::Struct && t->sd) {
            StringView sn = interner().name(t->sd->name);
            if (sn == "__ftl_i128") { out.push_back('n'); return; }
            if (sn == "__ftl_u128") { out.push_back('o'); return; }
            if (sn == "__ftl_ld") { out.push_back('e'); return; }
            if (sn == "__ftl_f128") { out.push_back('g'); return; }
            if (sn == "__ftl_f16") { out += "DF16_"; return; }
            if (sn == "__ftl_bf16") { out += "DF16b"; return; }
            mangle_struct_type(t, out);
            return;
        }

        // Special character types
        if (t->chr) {
            switch (t->chr) {
                case 1: out += "Du"; return; // char8_t
                case 2: out += "Ds"; return; // char16_t
                case 3: out += "Di"; return; // char32_t
                case 4: out.push_back('w'); return; // wchar_t
                default: break;
            }
        }

        // Builtin primitives (LP64 Itanium C++ ABI)
        switch (t->kind) {
            case TypeKind::Void: out.push_back('v'); return;
            case TypeKind::Bool: out.push_back('b'); return;
            case TypeKind::Char: out.push_back(t->alt == 1 ? 'a' : 'c'); return;
            case TypeKind::UChar: out.push_back('h'); return;
            case TypeKind::Short: out.push_back('s'); return;
            case TypeKind::UShort: out.push_back('t'); return;
            case TypeKind::Int: out.push_back('i'); return;
            case TypeKind::UInt: out.push_back('j'); return;
            case TypeKind::Long: out.push_back(t->alt == 2 ? 'x' : 'l'); return;
            case TypeKind::ULong: out.push_back(t->alt == 2 ? 'y' : 'm'); return;
            case TypeKind::Float: out.push_back('f'); return;
            case TypeKind::Double: out.push_back(t->alt == 1 ? 'e' : 'd'); return;
            default: out.push_back('v'); return;
        }
    }

    static const char* operator_code(StringView unqual, usize user_arity, bool is_member) {
        if (!unqual.starts_with("operator")) return nullptr;
        StringView op = unqual.substr(8);
        bool unary = is_member ? (user_arity == 0) : (user_arity == 1);
        if (op == " new") return "nw";
        if (op == " delete") return "dl";
        if (op == " new[]") return "na";
        if (op == " delete[]") return "da";
        if (op == "=") return "aS";
        if (op == "==") return "eq";
        if (op == "!=") return "ne";
        if (op == "<") return "lt";
        if (op == "<=") return "le";
        if (op == ">") return "gt";
        if (op == ">=") return "ge";
        if (op == "<=>") return "ss";
        if (op == "+") return unary ? "ps" : "pl";
        if (op == "-") return unary ? "ng" : "mi";
        if (op == "*") return unary ? "de" : "ml";
        if (op == "&") return unary ? "ad" : "an";
        if (op == "/") return "dv";
        if (op == "%") return "rm";
        if (op == "^") return "eo";
        if (op == "|") return "or";
        if (op == "~") return "co";
        if (op == "!") return "nt";
        if (op == "+=") return "pL";
        if (op == "-=") return "mI";
        if (op == "*=") return "mL";
        if (op == "/=") return "dV";
        if (op == "%=") return "rM";
        if (op == "^=") return "eO";
        if (op == "&=") return "aN";
        if (op == "|=") return "oR";
        if (op == "<<") return "ls";
        if (op == ">>") return "rs";
        if (op == "<<=") return "lS";
        if (op == ">>=") return "rS";
        if (op == "&&") return "aa";
        if (op == "||") return "oo";
        if (op == "++") return "pp";
        if (op == "--") return "mm";
        if (op == ",") return "cm";
        if (op == "->*") return "pm";
        if (op == "->") return "pt";
        if (op == "()") return "cl";
        if (op == "[]") return "ix";
        return nullptr;
    }

    void append_func_encoding(const Func* f, String& out, const char* dtor_override = nullptr) {
        StringView full = interner().name(f->method ? f->method : f->name);
        StringView unqual = full;
        if (!f->method) {
            usize angle = 0;
            usize last_cc = StringView::npos;
            for (usize i = 0; i + 1 < full.size(); ++i) {
                if (full[i] == '<') ++angle;
                else if (full[i] == '>' && angle) --angle;
                else if (angle == 0 && full[i] == ':' && full[i + 1] == ':') last_cc = i;
            }
            if (last_cc != StringView::npos) unqual = full.substr(last_cc + 2);
            if (usize lt = unqual.find('<'); lt != StringView::npos && !unqual.starts_with("operator"))
                unqual = unqual.substr(0, lt);
        }

        bool is_dtor = dtor_override != nullptr || (!f->is_ctor && unqual.starts_with("~"));
        bool is_conv = !f->is_ctor && !is_dtor && unqual.starts_with("operator ")
            && unqual != "operator new" && unqual != "operator delete"
            && unqual != "operator new[]" && unqual != "operator delete[]";
        bool is_tmpl = (f->inst_of && !f->inst_args.empty());
        bool is_member = (f->cls && f->cls->sd && !f->is_static);
        usize user_arity = f->ty->params.size() > f->hidden ? f->ty->params.size() - f->hidden : 0;

        Vec<ScopeItem> scopes;
        if (f->cls && f->cls->sd) {
            collect_struct_scopes(f->cls, scopes);
        } else if (f->ns || f->in_std) {
            collect_ns_chain(f->ns, scopes, f->in_std);
        }

        Type* ret_ty = f->ty->base;
        if (ret_ty->kind == TypeKind::Void && f->hidden > (is_member ? 1u : 0u)
            && !f->ty->params.empty() && f->ty->params[0]->kind == TypeKind::Ptr) {
            ret_ty = f->ty->params[0]->base;
        }

        auto emit_unqual = [&]() {
            if (is_tmpl) {
                StringView tname = interner().name(f->inst_of->name);
                if (const char* opc = operator_code(tname, user_arity, is_member)) out += opc;
                else append_source_name(tname, out);
                // Add template prefix to subs if inside nested name
                if (!scopes.empty()) {
                    String tkey = canonical_scope_key(scopes, scopes.size(), true);
                    if (const char* opc = operator_code(tname, user_arity, is_member)) tkey += opc;
                    else append_source_name(tname, tkey);
                    add_sub(tkey);
                }
                mangle_targs_list(f->inst_args, f->inst_of, out);
            } else if (dtor_override) {
                out += dtor_override;
            } else if (f->is_ctor) {
                out += (f->cls && f->cls->sd && f->cls->sd->has_pure_virtual) ? "C2" : "C1";
            } else if (is_dtor) {
                out += "D1";
            } else if (is_conv) {
                out += "cv";
                mangle_type(ret_ty, false, out);
            } else if (const char* opc = operator_code(unqual, user_arity, is_member)) {
                out += opc;
            } else {
                append_source_name(unqual, out);
            }
        };

        bool std_top = !is_member && scopes.size() == 1 && scopes[0].is_std;
        bool need_nested = (!scopes.empty() && !std_top) || is_member;
        if (std_top) {
            out += "St";
            emit_unqual();
        } else if (need_nested) {
            out.push_back('N');
            if (is_member) {
                if (f->vol_method) out.push_back('V');
                if (f->const_method) out.push_back('K');
                if (f->ref_qual == 1) out.push_back('R');
                else if (f->ref_qual == 2) out.push_back('O');
            }
            emit_scope_prefix(scopes, scopes.size(), out);
            emit_unqual();
            out.push_back('E');
        } else {
            emit_unqual();
        }

        // Return type is encoded ONLY for function template instantiations (non-ctor/dtor/conv)
        if (is_tmpl && !f->is_ctor && !is_dtor && !is_conv) {
            mangle_type(ret_ty, false, out);
        }

        // Parameter types
        usize first_param = f->hidden;
        usize total = f->ty->params.size();
        if (first_param >= total) {
            out.push_back(f->ty->variadic ? 'z' : 'v');
        } else {
            for (usize i = first_param; i < total; ++i) {
                u8 ecv = (f->param_cv.size() == total) ? f->param_cv[i] : 0;
                mangle_type(f->ty->params[i], true, out, ecv);
            }
            if (f->ty->variadic) out.push_back('z');
        }
    }

    String mangle_func(const Func* f) {
        String out = "_Z";
        append_func_encoding(f, out);
        return out;
    }

    String mangle_deleting_dtor(const Type* cls) {
        String out = "_ZN";
        Vec<ScopeItem> scopes;
        collect_struct_scopes(cls, scopes);
        emit_scope_prefix(scopes, scopes.size(), out);
        out += "D0Ev";
        return out;
    }

    String mangle_vtable(const Type* cls) {
        String out = "_ZTV";
        mangle_struct_type(cls, out);
        return out;
    }

    void collect_ns_abi_tags(u32 ns, Vec<StringView>& tags) const {
        for (; ns && ns < p.nss_.size(); ns = p.nss_[ns].parent) {
            if (p.nss_[ns].abi_tag) {
                StringView tag = interner().name(p.nss_[ns].abi_tag);
                if (!tag.empty() && !contains(tags, tag)) tags.push_back(tag);
            }
        }
    }

    void collect_type_abi_tags(const Type* t, Vec<StringView>& tags, int depth = 0) const {
        if (!t || depth > 8) return;
        while (t && (t->kind == TypeKind::Ptr || t->kind == TypeKind::Ref || t->kind == TypeKind::Array))
            t = t->base;
        if (!t) return;
        if (t->cv) t = t->unq;
        if (t->kind == TypeKind::Struct && t->sd) {
            const StructDef* sd = t->sd;
            if (sd->outer && sd->outer->sd) collect_type_abi_tags(sd->outer, tags, depth + 1);
            if (sd->ns) collect_ns_abi_tags(sd->ns, tags);
            const ThinVec<PlainPair<u32, TArg>>& pairs = sd->tmpl && sd->primary_args.empty() ? sd->bindings : sd->primary_args;
            for (const auto& [sym, a] : pairs)
                if (a.ty) collect_type_abi_tags(a.ty, tags, depth + 1);
        } else if (t->is_enum) {
            if (const Parser::EnumDef* ed = p.enum_def(t)) {
                if (ed->cls && ed->cls->sd) collect_type_abi_tags(ed->cls, tags, depth + 1);
                if (ed->ns) collect_ns_abi_tags(ed->ns, tags);
            }
        } else if (t->kind == TypeKind::Func) {
            collect_type_abi_tags(t->base, tags, depth + 1);
            for (const Type* pt : t->params) collect_type_abi_tags(pt, tags, depth + 1);
        }
    }

    Vec<StringView> var_abi_tags(const Var* g, const Vec<ScopeItem>& scopes) const {
        Vec<StringView> tags;
        if (g->ty) collect_type_abi_tags(g->ty, tags);
        if (tags.empty()) return tags;
        Vec<StringView> present;
        for (const ScopeItem& sc : scopes) {
            if (sc.kind == ScopeItem::Ns && !sc.ns_name.empty()) present.push_back(sc.ns_name);
            else if (sc.kind == ScopeItem::Struct && sc.cls && sc.cls->sd && sc.cls->sd->ns)
                collect_ns_abi_tags(sc.cls->sd->ns, present);
        }
        erase_if(tags, [&](StringView t) { return contains(present, t); });
        std::sort(tags.begin(), tags.end());
        return tags;
    }

    void append_var_encoding(const Var* g, String& out) {
        if (g->local_fn) {
            out.push_back('Z');
            append_func_encoding(g->local_fn, out);
            out.push_back('E');
            StringView unqual = interner().name(g->member_name ? g->member_name : g->name);
            append_source_name(unqual, out);
            if (g->local_scope_idx > 0) {
                out.push_back('_');
                if (g->local_scope_idx > 1) out += std::to_string(g->local_scope_idx - 2);
            }
            return;
        }
        Vec<ScopeItem> scopes;
        if (g->cls && g->cls->sd) {
            collect_struct_scopes(g->cls, scopes);
        } else if (g->ns || g->in_std) {
            collect_ns_chain(g->ns, scopes, g->in_std);
        }
        Vec<StringView> tags = var_abi_tags(g, scopes);
        auto emit_tags = [&]() {
            for (StringView tag : tags) {
                out.push_back('B');
                append_source_name(tag, out);
            }
        };
        bool is_vtmpl = (g->vtmpl && !g->vtmpl_args.empty());
        StringView unqual;
        if (is_vtmpl) {
            unqual = interner().name(g->vtmpl->name);
        } else {
            StringView full = interner().name(g->member_name ? g->member_name : g->name);
            unqual = full;
            if (!g->member_name) {
                usize cc = full.rfind("::");
                if (cc != StringView::npos) unqual = full.substr(cc + 2);
            }
        }
        if (scopes.empty()) {
            append_source_name(unqual, out);
            emit_tags();
            if (is_vtmpl) mangle_targs_list(g->vtmpl_args, g->vtmpl, out);
        } else if (scopes.size() == 1 && scopes[0].is_std) {
            out += "St";
            append_source_name(unqual, out);
            emit_tags();
            if (is_vtmpl) mangle_targs_list(g->vtmpl_args, g->vtmpl, out);
        } else {
            out.push_back('N');
            emit_scope_prefix(scopes, scopes.size(), out);
            append_source_name(unqual, out);
            emit_tags();
            if (is_vtmpl) {
                String tkey = canonical_scope_key(scopes, scopes.size(), true);
                append_source_name(unqual, tkey);
                add_sub(tkey);
                mangle_targs_list(g->vtmpl_args, g->vtmpl, out);
            }
            out.push_back('E');
        }
    }

    String mangle_var(const Var* g) {
        if (!g->local_fn && !g->cls && !g->ns && !g->in_std && !g->vtmpl) {
            Vec<ScopeItem> none;
            if (var_abi_tags(g, none).empty()) {
                // Unscoped C++ global variable is NOT mangled in Itanium C++ ABI!
                StringView full = interner().name(g->member_name ? g->member_name : g->name);
                return String(full);
            }
        }
        String out = "_Z";
        append_var_encoding(g, out);
        return out;
    }

    String mangle_guard(const Var* guarded_var) {
        String out = "_ZGV";
        append_var_encoding(guarded_var, out);
        return out;
    }

    String mangle_func_standalone(const Func* f) {
        ItaniumMangler m(p);
        return m.mangle_func(f);
    }

    String mangle_var_standalone(const Var* g) {
        ItaniumMangler m(p);
        return m.mangle_var(g);
    }
};

} // namespace Ftl
