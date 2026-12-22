// The built-in LightIR programs (runner/BackendPrograms.h).
#include "runner/BackendPrograms.h"

using namespace saqut::lir;

namespace saqut::driver {

// ================================================================ basic tests

unsigned gSrc = 0;

// i64 fib(i64 n) { return n < 2 ? n : fib(n-1) + fib(n-2); }   (test.saq lines 1-3)
void buildFib(Module &m) {
    Builder b(m);
    auto *t = &m.types;
    auto *f = m.addFunction("fib", t->i64(), {t->i64()});
    f->arg(0)->name = "n";
    f->loc = {gSrc, 1, 1};
    auto *entry = f->addBlock("entry"), *base = f->addBlock("base"), *rec = f->addBlock("rec");

    b.setInsertPoint(entry);
    b.setLoc(gSrc, 2, 5);
    b.condBr(b.icmp(Pred::SLT, f->arg(0), b.i64(2), "small"), base, rec);

    b.setInsertPoint(base);
    b.ret(f->arg(0));

    b.setInsertPoint(rec);
    b.setLoc(gSrc, 3, 5);
    auto *a = b.call(f, {b.sub(f->arg(0), b.i64(1))}, "a");
    auto *c = b.call(f, {b.sub(f->arg(0), b.i64(2))}, "b");
    b.ret(b.add(a, c, "r"));
    b.clearLoc();
}

// i64 sum(noalias readonly ptr data, i64 n)
void buildSum(Module &m) {
    Builder b(m);
    auto *t = &m.types;
    auto *f = m.addFunction("sum_i64", t->i64(), {t->ptr(), t->i64()});
    f->arg(0)->name = "data";
    f->arg(1)->name = "n";
    f->paramAttrs[0] = {.noAlias = true, .nonNull = true, .readOnly = true, .noCapture = true};
    f->attrs = FnAttr::ReadOnly;
    auto *entry = f->addBlock("entry"), *loop = f->addBlock("loop"), *exit = f->addBlock("exit");

    b.setInsertPoint(entry);
    auto *i = b.var(t->i64(), "i", b.i64(0));
    auto *s = b.var(t->i64(), "s", b.i64(0));
    b.condBr(b.icmp(Pred::SGT, f->arg(1), b.i64(0)), loop, exit);

    b.setInsertPoint(loop);
    auto *p = b.gep(t->i64(), f->arg(0), {i}, "p");
    b.assign(s, b.add(s, b.load(t->i64(), p, "x")));
    b.assign(i, b.add(i, b.i64(1)));
    b.condBr(b.icmp(Pred::SLT, i, f->arg(1)), loop, exit, BranchHint::Likely);

    b.setInsertPoint(exit);
    b.ret(s);
}

// dec invoice(dec price, i64 qty, dec taxRate) { return price * qty * (1 + taxRate); }
void buildDecimal(Module &m) {
    Builder b(m);
    auto *t = &m.types;
    {
        auto *f = m.addFunction("invoice", t->dec(), {t->dec(), t->i64(), t->dec()});
        b.setInsertPoint(f->addBlock("entry"));
        auto *sub = b.dmul(f->arg(0), b.intToDec(f->arg(1)), "subtotal");
        auto *k = b.dadd(b.dec("1"), f->arg(2), "k");
        b.ret(b.dmul(sub, k, "total"));
    }
    {
        auto *f = m.addFunction("split", t->dec(), {t->dec(), t->i64()});
        b.setInsertPoint(f->addBlock("entry"));
        b.ret(b.ddiv(f->arg(0), b.intToDec(f->arg(1)), "share"));
    }
    {
        auto *f = m.addFunction("dec_floor", t->i64(), {t->dec()});
        b.setInsertPoint(f->addBlock("entry"));
        b.ret(b.decToInt(f->arg(0), t->i64()));
    }
}

// ================================================================ new features

// switch + local variable (alloca + dbg.declare)
// i64 classify(i64 x) { switch x { 0 -> 10, 1 -> 20, 5 -> 50, _ -> -1 } }
void buildSwitch(Module &m) {
    Builder b(m);
    auto *t = &m.types;
    auto *f = m.addFunction("classify", t->i64(), {t->i64()});
    f->arg(0)->name = "x";
    f->loc = {gSrc, 10, 1};
    auto *entry = f->addBlock("entry"), *c0 = f->addBlock("c0"), *c1 = f->addBlock("c1"),
         *c5 = f->addBlock("c5"), *def = f->addBlock("default"), *done = f->addBlock("done");
    b.setInsertPoint(entry);
    b.setLoc(gSrc, 11, 3);
    auto *res = b.var(t->i64(), "result"); // $variable: automatically a DWARF local variable
    auto *sw = b.switch_(f->arg(0), def);
    sw->addCase(b.i64(0), c0);
    sw->addCase(b.i64(1), c1);
    sw->addCase(b.i64(5), c5);
    for (auto [bb, v] : {std::pair{c0, 10}, {c1, 20}, {c5, 50}, {def, -1}}) {
        b.setInsertPoint(bb);
        b.assign(res, b.i64(v));
        b.br(done);
    }
    b.setInsertPoint(done);
    b.ret(res);
    b.clearLoc();
}

// checked addition: returns INT64_MIN on overflow
void buildChecked(Module &m) {
    Builder b(m);
    auto *t = &m.types;
    auto *f = m.addFunction("checked_add", t->i64(), {t->i64(), t->i64()});
    auto *entry = f->addBlock("entry"), *ok = f->addBlock("ok"), *ovf = f->addBlock("overflow");
    b.setInsertPoint(entry);
    auto *sum = b.var(t->i64(), "sum");
    auto *r = b.intrinsic(Intrin::SAddOv, {f->arg(0), f->arg(1)}, "r");
    b.assign(sum, b.extractValue(r, {0}));
    b.condBr(b.extractValue(r, {1}, "of"), ovf, ok, BranchHint::Unlikely);
    b.setInsertPoint(ok);
    b.ret(sum);
    b.setInsertPoint(ovf);
    b.ret(b.i64(INT64_MIN));
}

// atomic: void atomic_inc(ptr counter, i64 n) { for n: counter.fetch_add(1, relaxed) }
//         i1 cas(ptr p, i64 expected, i64 desired)
void buildAtomics(Module &m) {
    Builder b(m);
    auto *t = &m.types;
    {
        auto *f = m.addFunction("atomic_inc", t->voidTy(), {t->ptr(), t->i64()});
        auto *entry = f->addBlock("entry"), *loop = f->addBlock("loop"), *exit = f->addBlock("exit");
        b.setInsertPoint(entry);
        auto *i = b.var(t->i64(), "i", b.i64(0));
        b.condBr(b.icmp(Pred::SGT, f->arg(1), b.i64(0)), loop, exit);
        b.setInsertPoint(loop);
        b.atomicRMW(RMWOp::Add, f->arg(0), b.i64(1), Ordering::Relaxed);
        b.assign(i, b.add(i, b.i64(1)));
        b.condBr(b.icmp(Pred::SLT, i, f->arg(1)), loop, exit);
        b.setInsertPoint(exit);
        b.ret();
    }
    {
        auto *f = m.addFunction("cas", t->i1(), {t->ptr(), t->i64(), t->i64()});
        b.setInsertPoint(f->addBlock("entry"));
        auto *r = b.cmpXchg(f->arg(0), f->arg(1), f->arg(2), Ordering::AcqRel);
        b.ret(b.extractValue(r, {1}));
    }
}

// function table (global constant) + indirect call
// i64 apply(i64 idx, i64 v) { return TABLE[idx](v); }   TABLE = [square, twice]
void buildIndirect(Module &m) {
    Builder b(m);
    auto *t = &m.types;
    auto *fnT = t->funcTy(t->i64(), {t->i64()});
    auto *sq = m.addFunction("square", t->i64(), {t->i64()}, Linkage::Internal);
    b.setInsertPoint(sq->addBlock("entry"));
    b.ret(b.mul(sq->arg(0), sq->arg(0)));
    auto *tw = m.addFunction("twice", t->i64(), {t->i64()}, Linkage::Internal);
    b.setInsertPoint(tw->addBlock("entry"));
    b.ret(b.add(tw->arg(0), tw->arg(0)));

    auto *table = m.addGlobal("TABLE", t->arrayTy(t->ptr(), 2), true);
    table->elems = {b.funcAddr(sq), b.funcAddr(tw)};

    auto *f = m.addFunction("apply", t->i64(), {t->i64(), t->i64()});
    b.setInsertPoint(f->addBlock("entry"));
    auto *slot = b.gep(t->arrayTy(t->ptr(), 2), table, {b.i64(0), f->arg(0)});
    auto *fp = b.load(t->ptr(), slot, "fp");
    b.ret(b.callIndirect(fnT, fp, {f->arg(1)}));
}

// intrinsics
void buildIntrinsics(Module &m) {
    Builder b(m);
    auto *t = &m.types;
    {
        auto *f = m.addFunction("popcnt", t->i64(), {t->i64()});
        f->attrs = FnAttr::ReadNone;
        b.setInsertPoint(f->addBlock("entry"));
        b.ret(b.intrinsic(Intrin::Ctpop, {f->arg(0)}));
    }
    {   // hypot_fma(a, b) = sqrt(fma(a, a, b*b))
        auto *f = m.addFunction("hypot_fma", t->f64(), {t->f64(), t->f64()});
        b.setInsertPoint(f->addBlock("entry"));
        auto *bb = b.fmul(f->arg(1), f->arg(1));
        b.ret(b.intrinsic(Intrin::Sqrt, {b.intrinsic(Intrin::Fma, {f->arg(0), f->arg(0), bb})}));
    }
    {   // void copy(ptr dst, ptr src, i64 n)
        auto *f = m.addFunction("copy", t->voidTy(), {t->ptr(), t->ptr(), t->i64()});
        b.setInsertPoint(f->addBlock("entry"));
        b.intrinsic(Intrin::Memcpy, {f->arg(0), f->arg(1), f->arg(2)});
        b.ret();
    }
}

// host function (FFI foundation) + global string + syscall escape hatch
void buildHost(Module &m, bool x86) {
    Builder b(m);
    auto *t = &m.types;
    auto *hostWrite = m.addFunction("host_write", t->i64(), {t->ptr(), t->i64()}, Linkage::Extern);
    auto *msg = m.addString("MSG", "  (hello from JIT code through host_write)\n");
    {
        auto *f = m.addFunction("hello", t->i64(), {});
        b.setInsertPoint(f->addBlock("entry"));
        b.ret(b.call(hostWrite, {msg, b.i64((int64_t)msg->bytes.size())}));
    }
    {
        auto *f = m.addFunction("sys_getpid", t->i64(), {});
        b.setInsertPoint(f->addBlock("entry"));
        b.ret(b.syscall(b.i64(x86 ? 39 : 172), {}));
    }
}

// shadow stack: i64 gc_demo(ptr ctx, ptr cb, ptr a, ptr b)
//   gcroot[0] = a; gcroot[1] = b; cb(ctx); return ptrtoint(gcroot[1])
void buildGc(Module &m) {
    Builder b(m);
    auto *t = &m.types;
    auto *f = m.addFunction("gc_demo", t->i64(), {t->ptr(), t->ptr(), t->ptr(), t->ptr()});
    f->gcSlots = 2;
    f->gcCtxArg = 0;
    b.setInsertPoint(f->addBlock("entry"));
    b.gcRootStore(0, f->arg(2));
    b.gcRootStore(1, f->arg(3));
    b.callIndirect(t->funcTy(t->voidTy(), {t->ptr()}), f->arg(1), {f->arg(0)});
    b.ret(b.ptrToInt(b.gcRootLoad(1)));
}

} // namespace saqut::driver
