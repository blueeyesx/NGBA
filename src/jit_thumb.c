/* Dynarec NGBA tahap 2: terjemahkan instruksi ALU Thumb (r0-r7) menjadi kode ARM.
 * Kode hasil: void f(u32* reg /r0/, u32* cpsr /r1/). Hanya memakai r2, r3, r12 (tidak perlu push).
 * Tahap 3: deretan instruksi ALU dijalankan sebagai kode ARM; sisanya tetap interpreter mGBA. */
#include "jit_thumb.h"
#include <mgba-util/common.h>
#include <mgba/internal/arm/arm.h>
#include <mgba/internal/arm/macros.h>
#include <string.h>

typedef unsigned int u32;

/* Terjemahkan satu instruksi. Mengembalikan posisi tulis baru, atau 0 bila belum didukung. */
static u32* emitThumb(u32* p, u32 op) {
	u32 rd = op & 7, rs = (op >> 3) & 7;
	if ((op >> 13) == 0 && ((op >> 11) & 3) != 3) {          /* LSL/LSR/ASR #imm */
		*p++ = 0xE5902000 | rs * 4;                          /* ldr r2,[r0,#rs] */
		*p++ = 0xE1B02002 | (((op >> 6) & 31) << 7) | (((op >> 11) & 3) << 5);
		*p++ = 0xE5802000 | rd * 4;                          /* str r2,[r0,#rd] */
	} else if ((op >> 11) == 3) {                            /* ADD/SUB reg atau imm3 */
		u32 v = (op >> 6) & 7, sub = (op >> 9) & 1;
		*p++ = 0xE5902000 | rs * 4;
		if (op & 0x400) {
			*p++ = (sub ? 0xE2522000 : 0xE2922000) | v;
		} else {
			*p++ = 0xE5903000 | v * 4;
			*p++ = sub ? 0xE0522003 : 0xE0922003;
		}
		*p++ = 0xE5802000 | rd * 4;
	} else if ((op >> 13) == 1) {                            /* MOV/CMP/ADD/SUB #imm8 */
		u32 k = (op >> 11) & 3, r = (op >> 8) & 7, imm = op & 0xFF;
		if (k == 0) *p++ = 0xE3B02000 | imm;                 /* movs r2,#imm */
		else {
			*p++ = 0xE5902000 | r * 4;
			*p++ = (k == 1 ? 0xE3520000 : k == 2 ? 0xE2922000 : 0xE2522000) | imm;
		}
		if (k != 1) *p++ = 0xE5802000 | r * 4;
	} else if ((op >> 10) == 0x10) {                         /* operasi ALU register */
		static const u32 ARM[16] = { 0xE0122003, 0xE0322003, 0, 0, 0, 0xE0B22003, 0xE0D22003, 0,
			0xE1120003, 0, 0xE1520003, 0xE1720003, 0xE1922003, 0, 0xE1D22003, 0xE1F02003 };
		u32 k = (op >> 6) & 15;
		if (!ARM[k]) return 0;
		*p++ = 0xE5902000 | rd * 4;
		*p++ = 0xE5903000 | rs * 4;
		*p++ = ARM[k];
		if (k != 8 && k != 10 && k != 11) *p++ = 0xE5802000 | rd * 4;
	} else return 0;
	return p;
}

static u32* emitBlock(u32* p, const u32* ops, int n) {
	int i;
	*p++ = 0xE591C000;            /* ldr r12,[r1]      */
	*p++ = 0xE128F00C;            /* msr cpsr_f, r12   */
	for (i = 0; i < n; ++i) { p = emitThumb(p, ops[i]); if (!p) return 0; }
	*p++ = 0xE10F2000;            /* mrs r2, cpsr      */
	*p++ = 0xE202220F;            /* and r2,r2,#NZCV   */
	*p++ = 0xE5913000;            /* ldr r3,[r1]       */
	*p++ = 0xE3C3320F;            /* bic r3,r3,#NZCV   */
	*p++ = 0xE1833002;            /* orr r3,r3,r2      */
	*p++ = 0xE5813000;            /* str r3,[r1]       */
	*p++ = 0xE12FFF1E;            /* bx lr             */
	return p;
}

/* ---- acuan dalam C (dipakai hanya oleh tes) ---- */
#define FN 0x80000000u
#define FZ 0x40000000u
#define FC 0x20000000u
#define FV 0x10000000u
static u32 nz(u32 f, u32 v) { return (f & ~(FN | FZ)) | (v & FN) | (v ? 0 : FZ); }
static u32 addc(u32* f, u32 a, u32 b, u32 c) {
	u32 r = a + b + c;
	u32 carry = c ? r <= a : r < a;
	*f = nz(*f, r) & ~(FC | FV);
	if (carry) *f |= FC;
	if ((~(a ^ b) & (a ^ r)) >> 31) *f |= FV;
	return r;
}
static void refThumb(u32* reg, u32* f, u32 op) {
	u32 rd = op & 7, rs = (op >> 3) & 7, c = (*f >> 29) & 1;
	if ((op >> 13) == 0 && ((op >> 11) & 3) != 3) {
		u32 k = (op >> 11) & 3, n = (op >> 6) & 31, v = reg[rs];
		if (k == 0) { if (n) { c = (v >> (32 - n)) & 1; v <<= n; } }
		else {
			u32 sign = (k == 2 && (v >> 31)) ? 0xFFFFFFFFu : 0;
			if (!n) { c = v >> 31; v = sign; }
			else { c = (v >> (n - 1)) & 1; v = (v >> n) | (sign << (32 - n)); }
		}
		reg[rd] = v; *f = (nz(*f, v) & ~FC) | (c ? FC : 0);
	} else if ((op >> 11) == 3) {
		u32 v = (op >> 6) & 7, b = (op & 0x400) ? v : reg[v];
		reg[rd] = (op & 0x200) ? addc(f, reg[rs], ~b, 1) : addc(f, reg[rs], b, 0);
	} else if ((op >> 13) == 1) {
		u32 k = (op >> 11) & 3, r = (op >> 8) & 7, imm = op & 0xFF;
		if (k == 0) { reg[r] = imm; *f = nz(*f, imm); }
		else if (k == 1) addc(f, reg[r], ~imm, 1);
		else if (k == 2) reg[r] = addc(f, reg[r], imm, 0);
		else reg[r] = addc(f, reg[r], ~imm, 1);
	} else {
		u32 k = (op >> 6) & 15, a = reg[rd], b = reg[rs], v;
		switch (k) {
		case 0:  v = a & b; break;
		case 1:  v = a ^ b; break;
		case 5:  reg[rd] = addc(f, a, b, c); return;
		case 6:  reg[rd] = addc(f, a, ~b, c); return;
		case 8:  *f = nz(*f, a & b); return;
		case 10: addc(f, a, ~b, 1); return;
		case 11: addc(f, a, b, 0); return;
		case 12: v = a | b; break;
		case 14: v = a & ~b; break;
		default: v = ~b; break;
		}
		reg[rd] = v; *f = nz(*f, v);
	}
}

static u32 rnd(u32* s) { *s ^= *s << 13; *s ^= *s >> 17; *s ^= *s << 5; return *s; }

int jit_selftest(unsigned int* buf, JitSync sync, unsigned int* badOp) {
	static const u32 EDGE[6] = { 0, 1, 0x7FFFFFFF, 0x80000000, 0xFFFFFFFF, 0x80000001 };
	typedef void (*Fn)(u32*, u32*);
	u32 seed = 0x1234567;
	int t, i;
	for (t = 1; t <= 4000; ++t) {
		u32 op, a[8], b[8], fa, fb, *end;
		do { op = rnd(&seed) & 0x7FFF; end = emitBlock(buf, &op, 1); } while (!end);
		for (i = 0; i < 8; ++i) { u32 r = rnd(&seed); a[i] = b[i] = (r & 1) ? EDGE[(r >> 1) % 6] : rnd(&seed); }
		fa = fb = rnd(&seed) & 0xF0000000;
		sync(buf, end);
		((Fn) buf)(a, &fa);
		refThumb(b, &fb, op);
		for (i = 0; i < 8; ++i) if (a[i] != b[i]) { *badOp = op; return t; }
		if (fa != fb) { *badOp = op; return t; }
	}
	return 0;
}

/* ---- tahap 3: sambungan ke loop CPU mGBA ---- */
#define BMIN 3        /* blok lebih pendek lebih mahal daripada interpreter */
#define BMAX 12
#define NBLOCK 4096
struct Block { u32 pc; int n; unsigned short op[BMAX]; u32* code; };
static struct Block blocks[NBLOCK];
static u32 *codeBase, *codeEnd, *codeAt;
static JitSync codeSync;
unsigned int jit_native_count = 0;   /* instruksi yang dijalankan native (untuk log) */
extern int (*ngbaJitHook)(struct ARMCore*);

static int supported(u32 op) {
	if ((op >> 13) <= 1) return 1;                       /* geser, ADD/SUB, imm8 */
	if ((op >> 10) == 0x10) return (0xDD63 >> ((op >> 6) & 15)) & 1;
	return 0;
}

static u32 fetch(struct ARMCore* cpu, int k) {   /* opcode ke-k dari instruksi berikutnya */
	u32 v;
	if (k < 2) return cpu->prefetch[k] & 0xFFFF;
	LOAD_16(v, (cpu->gprs[ARM_PC] + 2 * (k - 1)) & cpu->memory.activeMask, cpu->memory.activeRegion);
	return v & 0xFFFF;
}

static int jitRun(struct ARMCore* cpu) {
	u32 pc, ops[BMAX];
	struct Block* b;
	int i, n, cost;
	if (!supported(cpu->prefetch[0] & 0xFFFF) || !supported(cpu->prefetch[1] & 0xFFFF)) return 0;
	pc = cpu->gprs[ARM_PC];
	b = &blocks[(pc >> 1) & (NBLOCK - 1)];
	n = b->n;
	if (b->pc == pc && n) {   /* cocokkan opcode: kode di RAM bisa berubah */
		for (i = 0; i < n; ++i) if (fetch(cpu, i) != b->op[i]) { n = 0; break; }
	} else n = 0;
	if (!n) {
		while (n < BMAX) { u32 o = fetch(cpu, n); if (!supported(o)) break; ops[n++] = o; }
		if (n < BMIN) return 0;
		if (codeAt + BMAX * 4 + 16 > codeEnd) { memset(blocks, 0, sizeof(blocks)); codeAt = codeBase; }
		b->pc = pc; b->n = n; b->code = codeAt;
		for (i = 0; i < n; ++i) b->op[i] = (unsigned short) ops[i];
		{ u32* end = emitBlock(codeAt, ops, n); if (!end) { b->n = 0; return 0; } codeAt = end; }
		codeSync(b->code, codeAt);
	}
	/* jangan melewati event berikutnya (timer, video, interrupt) */
	cost = 1 + cpu->memory.activeSeqCycles16;
	if (cpu->cycles + (n - 1) * cost >= cpu->nextEvent) return 0;
#ifdef __arm__
	((void (*)(u32*, u32*)) b->code)((u32*) cpu->gprs, (u32*) &cpu->cpsr);
#else   /* uji di PC: acuan C menggantikan kode ARM */
	for (i = 0; i < n; ++i) refThumb((u32*) cpu->gprs, (u32*) &cpu->cpsr, b->op[i]);
#endif
	{
		u32 p0 = fetch(cpu, n), p1 = fetch(cpu, n + 1);
		cpu->prefetch[0] = p0;
		cpu->prefetch[1] = p1;
	}
	cpu->gprs[ARM_PC] += 2 * n;
	cpu->cycles += n * cost;
	jit_native_count += n;
	return 1;
}

void jit_attach(unsigned int* buf, unsigned int bytes, JitSync sync) {
	memset(blocks, 0, sizeof(blocks));
	codeBase = codeAt = buf; codeEnd = buf + bytes / 4; codeSync = sync;
	ngbaJitHook = jitRun;
}
void jit_detach(void) { ngbaJitHook = 0; }
