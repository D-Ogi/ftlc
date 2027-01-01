// MIT License, see LICENSE
#include "front/ast.h"
#include "plugin/plugin.h"
#include "support/diag.h"

namespace Ftl::Plugins::Logic {

using K = ExprKind;

struct Test {
    const Var* var;
    u64 cut;
    u64 last;
    K op;
    bool reversed;

    bool accepts(u64 x) const {
        switch (op) {
        case K::Eq: return x == cut;
        case K::Ne: return x != cut;
        case K::Lt: return x < cut;
        case K::Le: return x <= cut;
        case K::Gt: return x > cut;
        case K::Ge: return x >= cut;
        default: return false;
        }
    }
};

static bool integer(const Type* t) {
    return t && t->is_integer() && t->kind != TypeKind::Bool && !t->is_enum && !t->bitw && !t->atomic
        && !t->vol && !(t->cv & Type::cv_volatile) && t->size && t->size <= 8;
}

static bool zero_test(const Expr* e) {
    return e && e->kind == K::Eq && e->b && e->b->kind == K::Int && !e->b->ival && !e->b->var;
}

static bool read_test(const Expr* e, Test& test) {
    // The C++ front end can express the left operand of || as ((comparison == 0) == 0).
    if (zero_test(e) && zero_test(e->a) && e->a->a && e->a->a->kind >= K::Eq && e->a->a->kind <= K::Ge)
        e = e->a->a;
    if (!e || e->kind < K::Eq || e->kind > K::Ge || !e->a || !e->b) return false;
    bool reversed = e->a->kind == K::Int;
    const Expr* x = reversed ? e->b : e->a;
    const Expr* c = reversed ? e->a : e->b;
    // Do not look through a cast, member access, call, or other expression.
    if (x->kind != K::Var || !x->var || x->bit_width || c->kind != K::Int || c->var || c->is_func_addr()
        || c->vph() || !integer(x->ty) || !integer(c->ty) || !integer(x->var->ty)) return false;
    const Var* v = x->var;
    if (v->is_temp || v->runtime || v->alias || (v->cv & Var::obj_vol) || v->ty->kind != x->ty->kind
        || x->ty->kind != c->ty->kind || v->ty->size != x->ty->size || x->ty->size != c->ty->size) return false;
    K op = e->kind;
    if (reversed) {
        if (op == K::Lt) op = K::Gt;
        else if (op == K::Gt) op = K::Lt;
        else if (op == K::Le) op = K::Ge;
        else if (op == K::Ge) op = K::Le;
    }
    // Bias signed values into unsigned order. No negation of the signed minimum.
    u64 last = ~u64(0) >> (64 - 8 * x->ty->size);
    u64 sign = x->ty->is_unsigned() ? 0 : (last >> 1) + 1;
    test = {v, (u64(c->ival) & last) ^ sign, last, op, reversed};
    return true;
}

static Plugin::Pos pos(SrcLoc loc) {
    Plugin::Pos p{};
    p.loc_line = loc.line;
    p.col = loc.col;
    const char* file = nullptr;
    if (diag_line_file(loc.line, &file, &p.line) && file) p.file = file;
    else p.line = loc.line;
    return p;
}

static void compare(const Expr* lhs, const Expr* rhs, K op, Plugin::Diags& out) {
    Test a{}, b{};
    if (!read_test(lhs, a) || !read_test(rhs, b) || a.var != b.var || !lhs->loc.line || !rhs->loc.line
        || diag_line_in_system_header(lhs->loc.line) || diag_line_in_system_header(rhs->loc.line)) return;
    // For && seek true/true, for || false/false, for else-if false/true.
    // The only possible changes are at each constant and its successor.
    auto witness = [&](u64 x) {
        return a.accepts(x) == (op == K::LogAnd) && b.accepts(x) == (op != K::LogOr);
    };
    if (witness(0) || witness(a.cut) || witness(b.cut) || (a.cut < a.last && witness(a.cut + 1))
        || (b.cut < b.last && witness(b.cut + 1))) return;
    if (op == K::LogAnd)
        out.warning(pos(rhs->loc), "[logic-contradiction] these integer comparisons cannot both be true");
    else if (op == K::LogOr)
        out.warning(pos(rhs->loc), "[logic-tautology] at least one of these integer comparisons is always true");
    else {
        if (a.op == b.op && a.cut == b.cut && a.reversed == b.reversed && warn_on(Warn::DuplicatedCond)) return;
        out.warning(pos(rhs->loc), "[logic-shadowed] this else-if condition cannot hold after the previous test failed");
        out.note(pos(lhs->loc), "previous condition here");
    }
}

static void check(const Program& program, Plugin::Diags& out) {
    // Walk shared AST nodes once, without recursion on long binary chains.
    Vec<const Stmt*> statements;
    Vec<const Expr*> expressions;
    UnorderedSet<const Stmt*> seen_stmts;
    UnorderedSet<const Expr*> seen_exprs;
    for (const Func* f : program.funcs) {
        if (!f->body || f->runtime || f->implicit || f->body_errors || f->tmpl_inst || f->in_std) continue;
        statements.push_back(f->body);
        while (!statements.empty() || !expressions.empty()) {
            if (!expressions.empty()) {
                const Expr* e = expressions.back();
                expressions.pop_back();
                if (!seen_exprs.insert(e).second) continue;
                if (e->kind == K::LogAnd || e->kind == K::LogOr) compare(e->a, e->b, e->kind, out);
                if (e->body_stmt()) statements.push_back(e->body_stmt());
                for (const Expr* arg : e->cargs()) if (arg) expressions.push_back(arg);
                if (e->third()) expressions.push_back(e->third());
                if (e->b) expressions.push_back(e->b);
                if (e->a) expressions.push_back(e->a);
            } else {
                const Stmt* s = statements.back();
                statements.pop_back();
                if (!seen_stmts.insert(s).second) continue;
                const Stmt* next = s->else_stmt();
                if (next && next->kind == StmtKind::If && !s->init && !next->init)
                    compare(s->expr, next->expr, K::Cond, out);
                if (next) statements.push_back(next);
                if (s->body) statements.push_back(s->body);
                if (s->init) statements.push_back(s->init);
                for (usize i = s->clist().size(); i; --i)
                    if (const Stmt* child = s->clist()[i - 1]) statements.push_back(child);
                if (s->step_expr()) expressions.push_back(s->step_expr());
                if (s->expr) expressions.push_back(s->expr);
            }
        }
    }
}

}

FTLC_PLUGIN({.name = "logic", .check_ast = Ftl::Plugins::Logic::check});
