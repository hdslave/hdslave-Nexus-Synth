/* A QEMU 7.x TCG plug-in (linux-user, one guest thread): counts the guest instructions executed between each call of
 * the fixture's bench_begin and the following bench_end (tests/sp16-bench.cpp), and prints their average and maximum.
 *   qemu-arm -plugin ./count.so,begin=ADDR,end=ADDR fixture ...   (ADDR in hex, from nm) */
#include <qemu-plugin.h>

#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

QEMU_PLUGIN_EXPORT int qemu_plugin_version = QEMU_PLUGIN_VERSION;

static uint64_t executed, opened, total, highest, calls;
static uint64_t beginAt, endAt;
static int inside;

static void marker (unsigned int cpu, void* which)
{
    (void) cpu;
    if (which == &beginAt)
    {
        opened = executed, inside = 1;
        return;
    }
    if (! inside) return;
    const uint64_t n = executed - opened;
    total += n, ++calls, inside = 0;
    if (n > highest) highest = n;
}

static void translated (qemu_plugin_id_t id, struct qemu_plugin_tb* tb)
{
    (void) id;
    const size_t n = qemu_plugin_tb_n_insns (tb);
    for (size_t i = 0; i < n; ++i)
    {
        struct qemu_plugin_insn* insn = qemu_plugin_tb_get_insn (tb, i);
        const uint64_t at = qemu_plugin_insn_vaddr (insn);
        if (at == beginAt || at == endAt)
            qemu_plugin_register_vcpu_insn_exec_cb (insn, marker, QEMU_PLUGIN_CB_NO_REGS, at == beginAt ? (void*) &beginAt : (void*) &endAt);
        qemu_plugin_register_vcpu_insn_exec_inline (insn, QEMU_PLUGIN_INLINE_ADD_U64, &executed, 1);
    }
}

static void finished (qemu_plugin_id_t id, void* data)
{
    (void) id, (void) data;
    if (calls) fprintf (stderr, "guest instructions a callback: average %.0f, max %" PRIu64 " (%" PRIu64 " callbacks)\n", (double) total / (double) calls, highest, calls);
    else fprintf (stderr, "guest instructions a callback: no callbacks seen\n");
}

QEMU_PLUGIN_EXPORT int qemu_plugin_install (qemu_plugin_id_t id, const qemu_info_t* info, int argc, char** argv)
{
    (void) info;
    for (int i = 0; i < argc; ++i)
    {
        if (strncmp (argv[i], "begin=", 6) == 0) beginAt = strtoull (argv[i] + 6, NULL, 16);
        if (strncmp (argv[i], "end=", 4) == 0) endAt = strtoull (argv[i] + 4, NULL, 16);
    }
    if (beginAt == 0 || endAt == 0 || beginAt == endAt) return -1;
    qemu_plugin_register_vcpu_tb_trans_cb (id, translated);
    qemu_plugin_register_atexit_cb (id, finished, NULL);
    return 0;
}
