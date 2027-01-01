// MIT License, see LICENSE
// Microsoft Visual C++ x64 (Itanium->MSVC) C++ Name Mangler
// Included inside namespace Ftl from front/parser.cpp under FTL_ABI_WIN64.

#pragma once

namespace Ftl {

struct MsvcMangler {
    const Parser& p;
    String name_refs[10];
    usize name_refs_n = 0;
    String arg_refs[10];
    usize arg_refs_n = 0;

    explicit MsvcMangler(const Parser& parser) : p(parser) {}

    static char cv_code(u8 cv) {
        u8 c = cv & 3;
        return c == 0 ? 'A' : c == 1 ? 'B' : c == 2 ? 'C' : 'D';
    }

    static String encode_uint(u64 v) {
        if (v == 0) return "A@";
        if (v >= 1 && v <= 10) return String(1, char('0' + (v - 1)));
        char buf[20];
        int n = 0;
        while (v > 0) {
            buf[n++] = char('A' + (v & 0xF));
            v >>= 4;
        }
        String r;
        r.reserve(usize(n) + 1);
        for (int i = n - 1; i >= 0; --i) r.push_back(buf[i]);
        r.push_back('@');
        return r;
    }

    static String encode_int(i64 v, bool is_unsigned) {
        if (!is_unsigned && v < 0) {
            u64 mag = u64(-(v + 1)) + 1;
            return "?" + encode_uint(mag);
        }
        return encode_uint(u64(v));
    }

    String emit_ident(StringView s) {
        for (usize i = 0; i < name_refs_n; ++i)
            if (name_refs[i] == s) return String(1, char('0' + i));
        if (name_refs_n < 10) name_refs[name_refs_n++].assign(s.data(), s.size());
        String out;
        out.reserve(s.size() + 1);
        out.append(s.data(), s.size());
        out.push_back('@');
        return out;
    }

    String emit_backref_or_store(const String& encoded) {
        for (usize i = 0; i < name_refs_n; ++i)
            if (name_refs[i] == encoded) return String(1, char('0' + i));
        if (name_refs_n < 10) name_refs[name_refs_n++] = encoded;
        return encoded;
    }

    static bool is_anon_ns(StringView sn) {
        return sn.empty() || sn.starts_with("(tu") || sn.starts_with("(anonymous");
    }

    void emit_ns_chain(u32 ns, String& out, bool in_std) {
        for (; ns; ns = p.nss_[ns].parent) {
            StringView sn = p.nss_[ns].sym ? interner().name(p.nss_[ns].sym) : StringView();
            // The parser can represent std with a flag instead of a namespace node.
            in_std |= p.nss_[ns].in_std;
            if (!p.nss_[ns].parent && sn == "std") in_std = false;
            if (p.nss_[ns].inl && sn.starts_with("__")) continue;
            if (is_anon_ns(sn)) {
                out += emit_ident("?A0x00000000");
            } else {
                out += emit_ident(sn);
            }
        }
        if (in_std) out += emit_ident("std");
    }

    bool is_std_runtime_struct(const StructDef* sd, const TemplateDef* td) const {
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

    void mangle_targ(const TArg& a, bool is_unsigned_param, String& out) {
        if (a.ty) {
            if (a.ty->kind == TypeKind::TParam && a.ty->pack && a.ty->count == Type::unknown_count) {
                for (Type* e : a.ty->params) {
                    if (e->ntv) {
                        out += "$0";
                        out += encode_int(e->count, is_unsigned_param);
                    } else {
                        mangle_type(e, false, false, true, out);
                    }
                }
                return;
            }
            if (a.ty->kind == TypeKind::Func) {
                out += "$$A6A";
                mangle_func_sig(a.ty, 0, 0, nullptr, out);
                return;
            }
            mangle_type(a.ty, false, false, true, out);
            return;
        }
        if (a.fn()) {
            out += "$1";
            out += mangle_func_standalone(a.fn());
            return;
        }
        if (a.obj()) {
            out += "$1";
            out += mangle_var_standalone(a.obj());
            return;
        }
        bool uns = is_unsigned_param;
        if (a.vty) uns = a.vty->is_unsigned();
        out += "$0";
        out += encode_int(a.value, uns);
    }

    String build_template_id(StringView base_name, const Vec<TArg>& args, const TemplateDef* td) {
        MsvcMangler sub(p);
        String out = "?$";
        out += sub.emit_ident(base_name);
        for (usize i = 0; i < args.size(); ++i) {
            bool uns = false;
            if (td && i < td->params.size() && td->params[i].type_pos) {
                Tok tk = p.toks_[td->params[i].type_pos].kind;
                uns = (tk == Tok::KwUnsigned || tk == Tok::KwBool);
            }
            sub.mangle_targ(args[i], uns, out);
        }
        out += '@';
        return out;
    }

    String build_struct_template_id(const StructDef* sd, const TemplateDef* td) {
        StringView base = interner().name(td->name);
        if (td->runtime && base == "__ftl_astring") base = "basic_string";
        const ThinVec<PlainPair<u32, TArg>>& pairs = sd->tmpl && sd->primary_args.empty() ? sd->bindings : sd->primary_args;
        MsvcMangler sub(p);
        String out = "?$";
        out += sub.emit_ident(base);
        for (usize i = 0; i < pairs.size(); ++i) {
            bool uns = false;
            for (const TParamDef& tp : td->params)
                if (tp.sym == pairs[i].first && tp.type_pos) {
                    Tok tk = p.toks_[tp.type_pos].kind;
                    uns = (tk == Tok::KwUnsigned || tk == Tok::KwBool);
                    break;
                }
            sub.mangle_targ(pairs[i].second, uns, out);
        }
        out += '@';
        return out;
    }

    void emit_struct_scope(const Type* t, String& out) {
        const StructDef* sd = t->sd;
        if (sd->fn_wrapper && t->base && t->base->kind == TypeKind::Func) {
            MsvcMangler sub(p);
            String tid = "?$";
            tid += sub.emit_ident(p.move_only_wrappers_.contains(const_cast<StructDef*>(sd)) ? "move_only_function" : "function");
            tid += "$$A6A";
            sub.mangle_func_sig(t->base, 0, 0, nullptr, tid);
            tid += '@';
            out += emit_backref_or_store(tid);
            out += emit_ident("std");
            return;
        }
        if (t->is_string()) {
            MsvcMangler sub(p);
            String tid = "?$";
            tid += sub.emit_ident("basic_string");
            tid += "DU?$char_traits@D@std@@V?$allocator@D@2@@";
            out += emit_backref_or_store(tid);
            out += emit_ident("std");
            return;
        }
        if (sd->str_view) {
            MsvcMangler sub(p);
            String tid = "?$";
            tid += sub.emit_ident("basic_string_view");
            tid += "DU?$char_traits@D@std@@@";
            out += emit_backref_or_store(tid);
            out += emit_ident("std");
            return;
        }
        if (t->is_vector() && t->base) {
            MsvcMangler sub(p);
            String tid = "?$";
            tid += sub.emit_ident("vector");
            sub.mangle_type(t->base, false, false, true, tid);
            tid += "V";
            MsvcMangler asub(p);
            String atid = "?$";
            atid += asub.emit_ident("allocator");
            asub.mangle_type(t->base, false, false, true, atid);
            atid += '@';
            tid += sub.emit_backref_or_store(atid);
            tid += sub.emit_ident("std");
            tid += "@@";
            out += emit_backref_or_store(tid);
            out += emit_ident("std");
            return;
        }
        const TemplateDef* td = sd->tmpl ? sd->tmpl : sd->spec_of;
        if (td) {
            String tid = build_struct_template_id(sd, td);
            out += emit_backref_or_store(tid);
        } else {
            StringView n = interner().name(sd->linkage_name ? sd->linkage_name : sd->name);
            usize lt = n.find('<');
            if (lt != StringView::npos) n = n.substr(0, lt);
            usize cc = n.rfind("::");
            if (cc != StringView::npos) n = n.substr(cc + 2);
            if (n == "__ftl_div") n = "_div_t";
            else if (n == "__ftl_ldiv") n = "_ldiv_t";
            else if (n == "__ftl_lldiv") n = "_lldiv_t";
            out += emit_ident(n);
        }
        if (sd->local_class) {
            out += "?L_";
            out += std::to_string(reinterpret_cast<uintptr_t>(sd));
            out += '@';
        }
        if (sd->outer && sd->outer->sd) {
            emit_struct_scope(sd->outer, out);
        } else if (sd->ns || sd->in_std) {
            emit_ns_chain(sd->ns, out, sd->in_std);
        } else if (is_std_runtime_struct(sd, td)) {
            out += emit_ident("std");
        }
    }

    void mangle_udt(const Type* t, String& out) {
        const StructDef* sd = t->sd;
        bool msvc_std_class = false;
        if (const TemplateDef* td = sd->tmpl ? sd->tmpl : sd->spec_of; td && td->runtime) {
            StringView tn = interner().name(td->name);
            msvc_std_class = (tn == "allocator" || tn == "vector" || tn == "basic_string" || tn == "basic_string_view"
                              || tn == "function" || tn == "shared_ptr" || tn == "weak_ptr" || tn == "unique_ptr"
                              || tn == "deque" || tn == "list" || tn == "forward_list" || tn == "map" || tn == "set"
                              || tn == "multimap" || tn == "multiset" || tn == "unordered_map" || tn == "unordered_set"
                              || tn == "unordered_multimap" || tn == "unordered_multiset"
                              || tn == "lock_guard" || tn == "unique_lock" || tn == "shared_lock"
                              || tn == "initializer_list");
        }
        StringView sn = interner().name(sd->linkage_name ? sd->linkage_name : sd->name);
        // MSVC declares __m128d / __m256d / __m512d as struct (U), while __m128/__m128i/__m256/__m256i/__m512/__m512i/__m64 are union (T).
        bool msvc_simd_union = (sn == "__m128" || sn == "__m128i"
                                || sn == "__m256" || sn == "__m256i"
                                || sn == "__m512" || sn == "__m512i" || sn == "__m64");
        if (sd->fn_wrapper || t->is_string() || sd->str_view || t->is_vector() || msvc_std_class) {
            out.push_back('V');
        } else if (sd->is_union || msvc_simd_union) {
            out.push_back('T');
        } else if (sd->declared_as_class) {
            out.push_back('V');
        } else {
            out.push_back('U');
        }
        emit_struct_scope(t, out);
        out.push_back('@');
    }

    void mangle_enum(const Type* t, String& out) {
        out += "W4";
        const Parser::EnumDef* ed = p.enum_def(t);
        if (!ed || ed->anon || ed->key.empty()) {
            out += emit_ident("<unnamed-enum>");
            out.push_back('@');
            return;
        }
        StringView key = ed->key;
        if (usize h = key.find('#'); h != StringView::npos) key = key.substr(0, h);
        usize cc = key.rfind("::");
        StringView base = cc == StringView::npos ? key : key.substr(cc + 2);
        out += emit_ident(base);
        if (ed->cls && ed->cls->sd) {
            emit_struct_scope(ed->cls, out);
        } else if (ed->ns || ed->in_std) {
            emit_ns_chain(ed->ns, out, ed->in_std);
        } else if (ed->lib || (cc != StringView::npos && key.substr(0, cc) == "std")) {
            out += emit_ident("std");
        }
        out.push_back('@');
    }

    void mangle_array_dims(const Type* t, String& out) {
        Vec<i64> dims;
        for (const Type* a = t; a->kind == TypeKind::Array; a = a->base) dims.push_back(a->count > 0 ? a->count : 0);
        out.push_back('Y');
        out += encode_uint(u64(dims.size()));
        for (i64 d : dims) out += encode_uint(u64(d));
    }

    void mangle_func_sig(const Type* fn, usize skip_params, u8 ret_cv, const ParamCv* pcv, String& out, bool is_ctor_or_dtor = false) {
        if (is_ctor_or_dtor) {
            out.push_back('@');
        } else {
            Type* ret = fn->base;
            if (ret->kind == TypeKind::Void && skip_params > 0 && !fn->params.empty() && fn->params[0]->kind == TypeKind::Ptr
                && fn->params[0]->base && fn->params[0]->base->is_aggregate()) {
                // Only unwrap hidden sret when skip_params included sret (not `this`)
                ret = fn->params[0]->base;
            }
            mangle_type(ret, false, true, false, out, ret_cv);
        }
        usize total = fn->params.size();
        if (skip_params >= total) {
            out += fn->variadic ? "ZZ" : "XZ";
            return;
        }
        for (usize i = skip_params; i < total; ++i) {
            u8 extra_cv = (pcv && pcv->size() == total) ? (*pcv)[i] : 0;
            mangle_param(fn->params[i], extra_cv, out);
        }
        if (fn->variadic) {
            out += "ZZ";
        } else {
            out += "@Z";
        }
    }

    void mangle_param(const Type* raw, u8 extra_cv, String& out) {
        const Type* t = raw;
        if (t->kind == TypeKind::Ref && t->copy_in) t = t->base;
        // Build canonical key (independent of outer name_refs / arg_refs state) for arg_refs matching
        MsvcMangler canon(p);
        String key;
        canon.mangle_type(t, true, false, false, key, extra_cv);
        if (key.size() > 1) {
            for (usize k = 0; k < arg_refs_n; ++k)
                if (arg_refs[k] == key) {
                    out.push_back(char('0' + k));
                    return;
                }
        }
        String enc;
        mangle_type(t, true, false, false, enc, extra_cv);
        if (key.size() > 1 && arg_refs_n < 10) arg_refs[arg_refs_n++] = std::move(key);
        out += enc;
    }

    void mangle_type(const Type* raw, bool for_param, bool for_ret, bool for_targ, String& out, u8 extra_cv = 0) {
        const Type* t = raw;
        if (for_param && t->kind == TypeKind::Ref && t->copy_in) t = t->base;
        u8 cv = t->cv;
        if (for_ret) {
            if (extra_cv & Var::obj_const) cv |= Type::cv_const;
            if (extra_cv & Var::obj_vol) cv |= Type::cv_volatile;
        }
        if (t->cv) t = t->unq;

        // Pointers & References
        if (t->kind == TypeKind::Ptr) {
            if (t->nullp) {
                out += "$$T";
                return;
            }
            u8 ptr_cv = for_param
                ? u8(((extra_cv & Var::ptr_top_const) ? 1 : 0) | ((extra_cv & Var::ptr_top_vol) ? 2 : 0))
                : cv;
            char pcode = ptr_cv == 0 ? 'P' : ptr_cv == 1 ? 'Q' : ptr_cv == 2 ? 'R' : 'S';
            if (t->mem_of && t->mem_of->is_struct() && t->base && t->base->kind == TypeKind::Func) {
                // Member function pointer: P8<Cls>@@E<this_cv>A<ret><args>
                out.push_back(pcode);
                out.push_back('8');
                emit_struct_scope(t->mem_of, out);
                out.push_back('@');
                out.push_back('E');
                const Type* fn = t->base;
                u8 mcv = u8(t->pcv | (fn->fn_const ? 1 : 0) | (fn->fn_vol ? 2 : 0));
                out.push_back(cv_code(mcv));
                out.push_back('A');
                mangle_func_sig(fn, 1, 0, nullptr, out);
                return;
            }
            if (t->base && t->base->kind == TypeKind::Func) {
                // Plain function pointer: P6A<ret><args>
                out.push_back(pcode);
                out += "6A";
                mangle_func_sig(t->base, 0, 0, nullptr, out);
                return;
            }
            u8 pcv = u8(t->pcv | t->base->cv | (t->const_pointee ? 1 : 0) | (t->base->vol ? 2 : 0));
            if ((for_param || for_ret) && (extra_cv & Var::pointee_const)) pcv |= 1;
            out.push_back(pcode);
            out.push_back('E');
            if (for_param && (extra_cv & Var::ptr_restrict)) out.push_back('I');
            out.push_back(cv_code(pcv));
            const Type* pt = t->base->cv ? t->base->unq : t->base;
            if (pt->kind == TypeKind::Array) {
                mangle_array_dims(pt, out);
                const Type* el = pt;
                while (el->kind == TypeKind::Array) el = el->base;
                mangle_type(el, false, false, false, out);
            } else if (pt->kind == TypeKind::Ptr && !pt->nullp) {
                mangle_type(pcv ? Types::qual(const_cast<Type*>(pt), pcv) : pt, false, false, false, out);
            } else {
                mangle_type(pt, false, false, false, out);
            }
            return;
        }
        if (t->kind == TypeKind::Ref) {
            u8 rcv = u8(t->pcv | t->base->cv | (t->base->vol ? 2 : 0));
            if ((for_param || for_ret) && (extra_cv & Var::obj_const)) rcv |= 1;
            if ((for_param || for_ret) && (extra_cv & Var::obj_vol)) rcv |= 2;
            if (t->rref) out += "$$QE";
            else out += "AE";
            out.push_back(cv_code(rcv));
            const Type* pt = t->base->cv ? t->base->unq : t->base;
            if (pt->kind == TypeKind::Array) {
                mangle_array_dims(pt, out);
                const Type* el = pt;
                while (el->kind == TypeKind::Array) el = el->base;
                mangle_type(el, false, false, false, out);
            } else if (pt->kind == TypeKind::Func) {
                out += "6A";
                mangle_func_sig(pt, 0, 0, nullptr, out);
            } else if (pt->kind == TypeKind::Ptr && !pt->nullp) {
                mangle_type(rcv ? Types::qual(const_cast<Type*>(pt), rcv) : pt, false, false, false, out);
            } else {
                mangle_type(pt, false, false, false, out);
            }
            return;
        }
        if (t->mem_of && t->mem_of->is_struct() && t->base) {
            // Pointer to data member
            out += "PEQ";
            emit_struct_scope(t->mem_of, out);
            out.push_back('@');
            mangle_type(t->base, false, false, false, out);
            return;
        }
        if (t->kind == TypeKind::Array) {
            // Array decayed to pointer if param, else array encoding
            if (for_param) {
                out += "QEA";
                const Type* el = t->base;
                u8 ecv = el->cv;
                if (ecv) out.back() = cv_code(ecv);
                mangle_type(el->cv ? el->unq : el, false, false, false, out);
            } else {
                mangle_array_dims(t, out);
                const Type* el = t;
                while (el->kind == TypeKind::Array) el = el->base;
                mangle_type(el, false, false, false, out);
            }
            return;
        }

        if (t->kind == TypeKind::Func) {
            out += "$$A6A";
            mangle_func_sig(t, 0, 0, nullptr, out);
            return;
        }

        // Top-level cv-qualifier on template args (e.g., const int -> $$CBH)
        if (for_targ && cv) {
            out += "$$C";
            out.push_back(cv_code(cv));
        }

        // Enum
        if (t->is_enum) {
            if (for_ret) {
                out.push_back('?');
                out.push_back(cv_code(cv));
            }
            mangle_enum(t, out);
            return;
        }

        // Struct / Class / Union
        if (t->kind == TypeKind::Struct && t->sd) {
            if (for_ret) {
                out.push_back('?');
                out.push_back(cv_code(cv));
            }
            mangle_udt(t, out);
            return;
        }

        // Top-level cv-qualifier on scalar return types (e.g. const float -> ?BM)
        if (for_ret && cv && t->kind != TypeKind::Void) {
            out.push_back('?');
            out.push_back(cv_code(cv));
        }

        // Special character types
        if (t->chr) {
            switch (t->chr) {
                case 1: out += "_Q"; return; // char8_t
                case 2: out += "_S"; return; // char16_t
                case 3: out += "_U"; return; // char32_t
                case 4: out += "_W"; return; // wchar_t
                default: break;
            }
        }

        // Primitive types
        switch (t->kind) {
            case TypeKind::Void: out.push_back('X'); return;
            case TypeKind::Bool: out += "_N"; return;
            case TypeKind::Char: out.push_back(t->alt == 1 ? 'C' : 'D'); return;
            case TypeKind::UChar: out.push_back('E'); return;
            case TypeKind::Short: out.push_back('F'); return;
            case TypeKind::UShort: out.push_back('G'); return;
            case TypeKind::Int: out.push_back(t->alt == 3 ? 'J' : 'H'); return;
            case TypeKind::UInt: out.push_back(t->alt == 3 ? 'K' : 'I'); return;
            case TypeKind::Long: out += "_J"; return;
            case TypeKind::ULong: out += "_K"; return;
            case TypeKind::Float: out.push_back('M'); return;
            case TypeKind::Double: out.push_back(t->alt == 1 ? 'O' : 'N'); return;
            default: out.push_back('X'); return;
        }
    }

    static const char* operator_code(StringView unqual) {
        if (!unqual.starts_with("operator")) return nullptr;
        StringView op = unqual.substr(8);
        if (op == " new") return "??2";
        if (op == " delete") return "??3";
        if (op == " new[]") return "??_U";
        if (op == " delete[]") return "??_V";
        if (op == "=") return "??4";
        if (op == ">>") return "??5";
        if (op == "<<") return "??6";
        if (op == "!") return "??7";
        if (op == "==") return "??8";
        if (op == "!=") return "??9";
        if (op == "[]") return "??A";
        if (op == "->") return "??C";
        if (op == "*") return "??D";
        if (op == "++") return "??E";
        if (op == "--") return "??F";
        if (op == "-") return "??G";
        if (op == "+") return "??H";
        if (op == "&") return "??I";
        if (op == "->*") return "??J";
        if (op == "/") return "??K";
        if (op == "%") return "??L";
        if (op == "<") return "??M";
        if (op == "<=") return "??N";
        if (op == ">") return "??O";
        if (op == ">=") return "??P";
        if (op == ",") return "??Q";
        if (op == "()") return "??R";
        if (op == "~") return "??S";
        if (op == "^") return "??T";
        if (op == "|") return "??U";
        if (op == "&&") return "??V";
        if (op == "||") return "??W";
        if (op == "*=") return "??X";
        if (op == "+=") return "??Y";
        if (op == "-=") return "??Z";
        if (op == "/=") return "??_0";
        if (op == "%=") return "??_1";
        if (op == ">>=") return "??_2";
        if (op == "<<=") return "??_3";
        if (op == "&=") return "??_4";
        if (op == "|=") return "??_5";
        if (op == "^=") return "??_6";
        if (op == "<=>") return "??__M";
        return nullptr;
    }

    void append_func(const Func* f, String& out) {
        StringView full = interner().name(f->method ? f->method : f->name);
        StringView unqual = full;
        if (!f->method) {
            // Strip namespace/class prefix and template args from full name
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

        bool is_dtor = !f->is_ctor && unqual.starts_with("~");
        bool is_conv = !f->is_ctor && !is_dtor && unqual.starts_with("operator ")
            && unqual != "operator new" && unqual != "operator delete"
            && unqual != "operator new[]" && unqual != "operator delete[]";

        // 1. Unqualified name / special name / function template-id
        if (f->inst_of && !f->inst_args.empty()) {
            StringView tname = interner().name(f->inst_of->name);
            String tid = build_template_id(tname, f->inst_args, f->inst_of);
            out.push_back('?');
            out += tid;
            // Function template-id does NOT enter outer name_refs in MSVC
        } else if (f->is_ctor) {
            out += "??0";
        } else if (is_dtor) {
            out += "??1";
        } else if (is_conv) {
            out += "??B";
        } else if (const char* opc = operator_code(unqual)) {
            out += opc;
        } else {
            out.push_back('?');
            out += emit_ident(unqual);
        }

        // 2. Scope (class or namespace) + closing '@'
        if (f->cls && f->cls->sd) {
            emit_struct_scope(f->cls, out);
        } else if (f->ns || f->in_std) {
            emit_ns_chain(f->ns, out, f->in_std);
        }
        out.push_back('@');

        // 3. Access, static/virtual, calling convention, this-qualifiers
        if (f->cls && f->cls->sd) {
            u8 acc = f->access; // 0=public, 1=protected, 2=private
            char code;
            if (f->is_static) {
                code = acc == 2 ? 'C' : acc == 1 ? 'K' : 'S';
                out.push_back(code);
                out.push_back('A'); // __cdecl
            } else {
                if (f->is_virtual) code = acc == 2 ? 'E' : acc == 1 ? 'M' : 'U';
                else code = acc == 2 ? 'A' : acc == 1 ? 'I' : 'Q';
                out.push_back(code);
                if (f->ref_qual == 1) out.push_back('G');
                else if (f->ref_qual == 2) out.push_back('H');
                out.push_back('E'); // 64-bit this
                u8 mcv = u8((f->const_method ? 1 : 0) | (f->vol_method ? 2 : 0));
                out.push_back(cv_code(mcv));
                out.push_back('A'); // __cdecl
            }
        } else {
            out += "YA"; // free function __cdecl
        }

        // 4. Return type + parameter list
        // Note: f->hidden counts hidden params at start of f->ty->params (sret and/or this).
        // For aggregate returns, f->ty->base is already the return type (or void if rewritten).
        bool has_sret = f->ty->base->is_aggregate() && f->hidden > 0;
        Type* ret_ty = f->ty->base;
        if (ret_ty->kind == TypeKind::Void && f->hidden > (f->cls && !f->is_static ? 1u : 0u)
            && !f->ty->params.empty() && f->ty->params[0]->kind == TypeKind::Ptr) {
            ret_ty = f->ty->params[0]->base;
        }
        (void)has_sret;
        if (f->is_ctor || is_dtor) {
            out.push_back('@');
        } else {
            mangle_type(ret_ty, false, true, false, out, f->ret_cv);
        }

        usize first_param = f->hidden;
        usize total = f->ty->params.size();
        if (first_param >= total) {
            out += f->ty->variadic ? "ZZ" : "XZ";
        } else {
            for (usize i = first_param; i < total; ++i) {
                u8 ecv = (f->param_cv.size() == total) ? f->param_cv[i] : 0;
                mangle_param(f->ty->params[i], ecv, out);
            }
            if (f->ty->variadic) out += "ZZ";
            else out += "@Z";
        }
    }

    String mangle_func(const Func* f) {
        String out;
        append_func(f, out);
        return out;
    }

    String mangle_var(const Var* g) {
        String out;
        if (g->local_fn) {
            if (g->local_guard_idx >= 0) {
                String tss = "$TSS" + std::to_string(g->local_guard_idx);
                out.push_back('?');
                out += emit_ident(tss);
            } else {
                StringView unqual = interner().name(g->member_name ? g->member_name : g->name);
                out.push_back('?');
                out += emit_ident(unqual);
            }
            out.push_back('?');
            out += encode_uint(2 + u64(g->local_scope_idx));
            out.push_back('?');
            append_func(g->local_fn, out);
            arg_refs_n = 0;
            out += "@4";
        } else {
            if (g->vtmpl && !g->vtmpl_args.empty()) {
                StringView tname = interner().name(g->vtmpl->name);
                String tid = build_template_id(tname, g->vtmpl_args, g->vtmpl);
                out.push_back('?');
                out += tid;
            } else {
                StringView full = interner().name(g->member_name ? g->member_name : g->name);
                StringView unqual = full;
                if (!g->member_name) {
                    usize cc = full.rfind("::");
                    if (cc != StringView::npos) unqual = full.substr(cc + 2);
                }
                out.push_back('?');
                out += emit_ident(unqual);
            }
            if (g->cls && g->cls->sd) {
                emit_struct_scope(g->cls, out);
                out.push_back('@');
                // 0=private, 1=protected, 2=public
                char acc_ch = g->access == 2 ? '0' : g->access == 1 ? '1' : '2';
                out.push_back(acc_ch);
            } else {
                if (g->ns || g->in_std) emit_ns_chain(g->ns, out, g->in_std);
                out.push_back('@');
                out.push_back('3');
            }
        }
        const Type* t = g->ty;
        u8 vcv = u8(t->cv | ((g->cv & Var::obj_const) ? 1 : 0) | ((g->cv & Var::obj_vol) ? 2 : 0));
        if (t->cv) t = t->unq;
        if (t->kind == TypeKind::Array) {
            // Global 1D array: <P|Q|R|S><ecv><elem><vcv>
            // Global multi-D array: <P|Q|R|S>AY<dims>[$$C<leaf_cv>]<elem>A
            const Type* el = t->base;
            u8 ecv = u8(el->cv | vcv);
            char pcode = ecv == 0 ? 'P' : ecv == 1 ? 'Q' : ecv == 2 ? 'R' : 'S';
            out.push_back(pcode);
            const Type* ue = el->cv ? el->unq : el;
            if (ue->kind == TypeKind::Array) {
                out.push_back('A');
                mangle_array_dims(ue, out);
                while (ue->kind == TypeKind::Array) ue = ue->base;
                u8 leaf_cv = u8(ue->cv | ecv);
                if (leaf_cv) {
                    out += "$$C";
                    out.push_back(cv_code(leaf_cv));
                }
                mangle_type(ue->cv ? ue->unq : ue, false, false, false, out);
                out.push_back('A');
                return out;
            }
            out.push_back(cv_code(ecv));
            mangle_type(ue, false, false, false, out);
            out.push_back(cv_code(vcv));
            return out;
        }
        if (t->kind == TypeKind::Ptr && t->base && t->base->kind == TypeKind::Func) {
            mangle_type(t, false, false, false, out);
            out.push_back('E');
            out.push_back(cv_code(vcv));
            return out;
        }
        if (t->kind == TypeKind::Ptr && !t->nullp && !(t->base && t->base->kind == TypeKind::Func)) {
            // Pointer global: <P|Q|R|S>E<pcv><T>E<pcv>
            u8 pcv = u8(t->pcv | t->base->cv | (t->const_pointee ? 1 : 0) | ((g->cv & Var::pointee_const) ? 1 : 0));
            char pcode = vcv == 0 ? 'P' : vcv == 1 ? 'Q' : vcv == 2 ? 'R' : 'S';
            out.push_back(pcode);
            out.push_back('E');
            out.push_back(cv_code(pcv));
            const Type* pt = t->base->cv ? t->base->unq : t->base;
            if (pt->kind == TypeKind::Ptr && !pt->nullp) {
                mangle_type(pcv ? Types::qual(const_cast<Type*>(pt), pcv) : pt, false, false, false, out);
            } else {
                mangle_type(pt, false, false, false, out);
            }
            out.push_back('E');
            out.push_back(cv_code(pcv));
            return out;
        }
        mangle_type(t, false, false, false, out);
        out.push_back(cv_code(vcv));
        return out;
    }

    String mangle_vtable(const Type* cls) {
        String out = "??_7";
        emit_struct_scope(cls, out);
        out += "@6B@";
        return out;
    }

    String mangle_deleting_dtor(const Type* cls) {
        String out = "??_G";
        emit_struct_scope(cls, out);
        out += "@UEAAPEAXI@Z";
        return out;
    }

    String mangle_func_standalone(const Func* f) {
        MsvcMangler m(p);
        return m.mangle_func(f);
    }

    String mangle_var_standalone(const Var* g) {
        MsvcMangler m(p);
        return m.mangle_var(g);
    }
};

} // namespace Ftl
