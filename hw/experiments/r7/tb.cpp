// R7 test bench: CV32E40P with one 128 KB RAM on both ports and a few
// memory-mapped registers. See docs/research/r7-console-cpu.md.
//
//   tb <program.bin> [-c max-cycles] [-g stall-cycles] [-t trace.vcd from to]
//   tbc <program.bin> -i input.log [-w words.trace] [-f frames] [-n frames] [-e bss-end]   (console build)
//
//   -c   stop after this many cycles (default 50 000 000)
//   -g   hold data_gnt low for this many cycles on every store to a
//        register (0x1000_0000 and up), as a full FIFO would (M3-I2)
//   -t   write a waveform of cycles [from, to) (needs a --trace build)
//
// Both ports follow OBI: a request is accepted at the clock edge where req
// and gnt are both high; read data comes back with rvalid one cycle later.
//
// Registers (stores unless noted):
//   0x1000_0000  output word: printed as "out <hex>"
//   0x1000_0004  exit: ends the run with this code
//   0x1000_0008  character: printed to stdout
//   0x1000_000C  load: cycle counter (low 32 bits)
//
// The console build (-DCONSOLE, experiments 3-4) adds a stand-in GPU: the C
// reference model. It runs the real game with M1's input log:
//   0x1000_0010  store: a GPU command word (to the model; -w saves them all)
//   0x1000_0014  load: the next read-back word from the model
//   0x1000_0018  load: this frame's buttons, from the input log (-i)
// Frames end at each FLIP the model runs; -f saves each displayed frame
// (pf8frame format) and -n stops after that many (default: the whole log).
// Before starting it fills RAM above the program with a pattern, and at the
// end reports how deep the stack went.
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <algorithm>
#include <cstring>
#include <vector>

#include "Vcv32e40p_top.h"
#ifdef CONSOLE
extern "C" {
#include "pf8ref.h"
}
#endif
#if VM_TRACE
#include "verilated_vcd_c.h"
#endif

static constexpr uint32_t kRamBytes = 128 * 1024;
static constexpr uint32_t kIoBase = 0x10000000;

int main(int argc, char **argv)
{
    const char *prog = nullptr, *trace = nullptr;
    long max_cycles = 50'000'000, stall = 0, trace_from = 0, trace_to = 0;
#ifdef CONSOLE
    const char *log_path = nullptr, *words_path = nullptr, *frames_path = nullptr;
    long max_frames = -1;
    uint32_t bss_end = 0;   // -e: end of .bss; the stack is everything written above it
    max_cycles = 4'000'000'000;
#endif
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "-c") && i + 1 < argc) max_cycles = atol(argv[++i]);
        else if (!strcmp(argv[i], "-g") && i + 1 < argc) stall = atol(argv[++i]);
        else if (!strcmp(argv[i], "-t") && i + 3 < argc) {
            trace = argv[++i];
            trace_from = atol(argv[++i]);
            trace_to = atol(argv[++i]);
        }
#ifdef CONSOLE
        else if (!strcmp(argv[i], "-i") && i + 1 < argc) log_path = argv[++i];
        else if (!strcmp(argv[i], "-w") && i + 1 < argc) words_path = argv[++i];
        else if (!strcmp(argv[i], "-f") && i + 1 < argc) frames_path = argv[++i];
        else if (!strcmp(argv[i], "-n") && i + 1 < argc) max_frames = atol(argv[++i]);
        else if (!strcmp(argv[i], "-e") && i + 1 < argc) bss_end = (uint32_t)strtoul(argv[++i], nullptr, 0);
#endif
        else prog = argv[i];
    }
    if (!prog) {
        fprintf(stderr, "usage: %s <program.bin> [-c max-cycles] [-g stall-cycles] [-t trace.vcd from to]\n", argv[0]);
        return 2;
    }
    std::vector<uint8_t> ram(kRamBytes, 0);
    FILE *f = fopen(prog, "rb");
    if (!f) { perror(prog); return 2; }
    size_t n = fread(ram.data(), 1, ram.size(), f);
    fclose(f);
#ifdef CONSOLE
    static constexpr uint32_t kPattern = 0xA5C3E1F7;
    for (uint32_t a = (n + 3) & ~3u; a < kRamBytes; a += 4) memcpy(&ram[a], &kPattern, 4);
    std::vector<uint8_t> input;
    if (!log_path) { fprintf(stderr, "-i input.log needed\n"); return 2; }
    {
        FILE *lf = fopen(log_path, "rb");
        if (!lf) { perror(log_path); return 2; }
        uint8_t b[12];
        if (fread(b, 1, 12, lf) != 12 || memcmp(b, "PF8I", 4)) { fprintf(stderr, "bad input log\n"); return 2; }
        int c;
        while ((c = fgetc(lf)) != EOF) input.push_back((uint8_t)c);
        fclose(lf);
        // The log's seed (bytes 8-11) is the program's to know: it is built in.
    }
    if (max_frames < 0 || max_frames > (long)input.size()) max_frames = (long)input.size();
    static pf8ref gpu;
    pf8ref_init(&gpu);
    FILE *words_out = words_path ? fopen(words_path, "wb") : nullptr;
    FILE *frames_out = frames_path ? fopen(frames_path, "wb") : nullptr;
    long frame_start = 0, frame_max = 0, gpu_words = 0;
    std::vector<long> frame_cycles;
#endif

    Vcv32e40p_top t;
#if VM_TRACE
    VerilatedVcdC *vcd = nullptr;
    if (trace) {
        Verilated::traceEverOn(true);
        vcd = new VerilatedVcdC;
        t.trace(vcd, 99);
        vcd->open(trace);
    }
#else
    if (trace) fprintf(stderr, "not built with --trace; ignoring -t\n");
#endif
    t.boot_addr_i = 0; t.mtvec_addr_i = 0; t.dm_halt_addr_i = 0; t.hart_id_i = 0;
    t.dm_exception_addr_i = 0; t.irq_i = 0; t.debug_req_i = 0; t.pulp_clock_en_i = 1;
    t.scan_cg_en_i = 0; t.fetch_enable_i = 1; t.instr_gnt_i = 1; t.data_gnt_i = 1;

    auto rd = [&](uint32_t a) { uint32_t v; memcpy(&v, &ram[a % kRamBytes & ~3u], 4); return v; };
    long cyc = 0, stores_io = 0, stall_cycles = 0, stall_left = -1;
    int code = -1;
    auto edge = [&](int clk) {
        t.clk_i = clk;
        t.eval();
#if VM_TRACE
        if (vcd && cyc >= trace_from && cyc < trace_to) vcd->dump((uint64_t)(2 * cyc + (clk ? 1 : 0)));
#endif
    };
    // Reset must *fall*: many flip-flops reset on negedge rst_ni, and the
    // FPU's clock is gated off while it is idle, so holding rst_ni low from
    // the start would never reset them (M3-I1).
    t.rst_ni = 1;
    edge(0);
    t.rst_ni = 0;
    for (int i = 0; i < 4; i++) { edge(0); edge(1); }
    t.rst_ni = 1;

    auto start = std::chrono::steady_clock::now();
    while (cyc < max_cycles && code < 0) {
        edge(0);
        // Requests this cycle. Instruction port: always granted.
        bool ireq = t.instr_req_o;
        uint32_t iaddr = t.instr_addr_o;
        bool dreq = t.data_req_o;
        uint32_t daddr = t.data_addr_o;
        bool io_store = dreq && t.data_we_o && daddr >= kIoBase;
        // Data port: a store to a register may be held off for `stall` cycles.
        bool dgnt = true;
        if (io_store && stall) {
            if (stall_left < 0) stall_left = stall;   // a new store arrives
            if (stall_left > 0) { dgnt = false; stall_left--; stall_cycles++; }
        }
        t.data_gnt_i = dgnt;
        t.eval();
        bool dacc = dreq && dgnt;
        uint32_t drdata = 0;
        if (dacc) {
            if (t.data_we_o) {
                uint32_t w = t.data_wdata_o;
                if (daddr >= kIoBase) {
                    stores_io++;
                    stall_left = -1;
                    if (daddr == kIoBase) printf("out %08x (%d)\n", w, (int)w);
                    else if (daddr == kIoBase + 4) code = (int)w;
                    else if (daddr == kIoBase + 8) putchar((int)(w & 0xFF));
#ifdef CONSOLE
                    else if (daddr == kIoBase + 16) {
                        uint8_t b[4] = {(uint8_t)w, (uint8_t)(w >> 8), (uint8_t)(w >> 16), (uint8_t)(w >> 24)};
                        if (words_out) fwrite(b, 1, 4, words_out);
                        gpu_words++;
                        uint32_t before = gpu.flips;
                        pf8ref_write(&gpu, w);
                        if (gpu.flips != before) {   // a frame is finished
                            long c = cyc - frame_start;
                            frame_cycles.push_back(c);
                            if (c > frame_max) frame_max = c;
                            frame_start = cyc;
                            if (frames_out) {
                                static uint8_t fr[PF8G_SCREEN_W * PF8G_SCREEN_H];
                                pf8ref_frame(&gpu, fr);
                                fwrite(fr, 1, sizeof fr, frames_out);
                            }
                            if ((long)gpu.flips >= max_frames) code = 0;
                        }
                    }
#endif
                } else {
                    for (int b = 0; b < 4; b++)
                        if (t.data_be_o >> b & 1) ram[(daddr % kRamBytes & ~3u) + b] = (uint8_t)(w >> (8 * b));
                }
            } else {
                drdata = daddr == kIoBase + 12 ? (uint32_t)cyc : rd(daddr);
#ifdef CONSOLE
                if (daddr == kIoBase + 20 && !pf8ref_read(&gpu, &drdata)) drdata = 0;
                if (daddr == kIoBase + 24) drdata = gpu.flips < input.size() ? input[gpu.flips] & 0x3F : 0;
#endif
            }
        }
        edge(1);
        cyc++;
        // Answers one cycle later.
        t.instr_rvalid_i = ireq;
        t.instr_rdata_i = ireq ? rd(iaddr) : 0;
        t.data_rvalid_i = dacc;
        t.data_rdata_i = drdata;
    }
    double secs = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
#if VM_TRACE
    if (vcd) vcd->close();
#endif
    printf("program %zu bytes, %ld cycles, exit=%d, %ld register stores, %ld stall cycles\n", n, cyc, code,
           stores_io, stall_cycles);
    printf("simulation: %.2f s, %.0f cycles/s\n", secs, cyc / secs);
#ifdef CONSOLE
    if (words_out) fclose(words_out);
    if (frames_out) fclose(frames_out);
    long total = 0;
    for (long c : frame_cycles) total += c;
    size_t nf = frame_cycles.size();
    printf("%zu frames, %ld GPU words, %u GPU errors\n", nf, gpu_words, gpu.errors);
    if (nf > 1) {
        long rest_max = 0;
        for (size_t i = 1; i < nf; i++) rest_max = std::max(rest_max, frame_cycles[i]);
        printf("CPU cycles per frame: frame 0 %ld; frames 1+ average %ld, max %ld\n", frame_cycles[0],
               (total - frame_cycles[0]) / (long)(nf - 1), rest_max);
    }
    // Stack depth: the lowest word above .bss no longer holding the pattern.
    if (bss_end) {
        uint32_t low = kRamBytes;
        for (uint32_t a = (bss_end + 3) & ~3u; a < kRamBytes; a += 4)
            if (memcmp(&ram[a], &kPattern, 4)) { low = a; break; }
        printf("stack used: %u bytes (free RAM between .bss and the stack: %u bytes)\n", kRamBytes - low,
               low - bss_end);
    }
    printf("frames/s simulated: %.1f\n", nf / secs);
#endif
    return code == 0 ? 0 : 1;
}
