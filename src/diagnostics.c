#include <3ds.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unwind.h>
#include "diagnostics.h"

#define LOG_DIR "/3ds/jinyong-legend/logs"
static u8 exceptionStack[8192] __attribute__((aligned(8)));
static ERRF_ExceptionData exceptionData;
static int reporting;

void diagnosticsLog(const char *level, const char *message)
{
    FILE *file = fopen("sdmc:" LOG_DIR "/game.log", "a");
    if (!file) return;
    fprintf(file, "%ld [%s] %s\n", (long)time(NULL), level, message);
    fclose(file);
}

// Use FS directly so an exception inside stdio cannot lock the crash file.
void diagnosticsCrash(const char *message)
{
    Handle file;
    if (R_FAILED(FSUSER_OpenFileDirectly(&file, ARCHIVE_SDMC, fsMakePath(PATH_EMPTY, ""),
            fsMakePath(PATH_ASCII, LOG_DIR "/crash.log"), FS_OPEN_WRITE | FS_OPEN_CREATE, 0))) return;
    u64 offset;
    u32 written;
    if (R_SUCCEEDED(FSFILE_GetSize(file, &offset)))
        FSFILE_Write(file, &written, offset, message, strlen(message), FS_WRITE_FLUSH);
    FSFILE_Close(file);
}

typedef struct {
    u32 pc[32];
    unsigned count;
} Backtrace;

static _Unwind_Reason_Code collectFrame(struct _Unwind_Context *context, void *arg)
{
    Backtrace *trace = arg;
    if (trace->count == 32) return _URC_END_OF_STACK;
    trace->pc[trace->count++] = _Unwind_GetIP(context);
    return _URC_NO_REASON;
}

void __real_abort(void) __attribute__((noreturn));
void __wrap_abort(void) __attribute__((noreturn));
void __wrap_abort(void)
{
    if (!__atomic_exchange_n(&reporting, 1, __ATOMIC_RELAXED)) {
        Backtrace trace = {0};
        char report[1024];
        int pos = snprintf(report, sizeof(report), "\n%ld native abort, backtrace:\n", (long)time(NULL));
        _Unwind_Backtrace(collectFrame, &trace);
        for (unsigned i = 0; i < trace.count; ++i)
            pos += snprintf(report + pos, sizeof(report) - pos, "#%u %08lx\n", i, (unsigned long)trace.pc[i]);
        diagnosticsCrash(report);
    }
    __real_abort();
}

static void __attribute__((target("arm"), noreturn))
onException(ERRF_ExceptionInfo *info, CpuRegisters *regs)
{
    if (!__atomic_exchange_n(&reporting, 1, __ATOMIC_RELAXED)) {
        char report[2048];
        int pos = snprintf(report, sizeof(report),
            "\nCPU exception %u FAR=%08lx FSR=%08lx PC=%08lx LR=%08lx SP=%08lx CPSR=%08lx\n",
            (unsigned)info->type, info->far, info->fsr, regs->pc, regs->lr, regs->sp, regs->cpsr);
        for (unsigned i = 0; i < 13; ++i)
            pos += snprintf(report + pos, sizeof(report) - pos, "r%u=%08lx ", i, regs->r[i]);
        pos += snprintf(report + pos, sizeof(report) - pos, "\nRaw stack words from SP:\n");
        MemInfo memory;
        PageInfo page;
        if (!(regs->sp & 3) && R_SUCCEEDED(svcQueryMemory(&memory, &page, regs->sp)) &&
                (memory.perm & MEMPERM_READ)) {
            u32 count = (memory.size - (regs->sp - memory.base_addr)) / 4;
            const u32 *stack = (const u32 *)regs->sp;
            for (unsigned i = 0; i < count && i < 64; ++i)
                pos += snprintf(report + pos, sizeof(report) - pos, "%08lx%c", stack[i], i % 8 == 7 ? '\n' : ' ');
        }
        diagnosticsCrash(report);
    }
    ERRF_ExceptionHandler(info, regs);
}

void diagnosticsInit(void)
{
    mkdir("sdmc:/3ds", 0777);
    mkdir("sdmc:/3ds/jinyong-legend", 0777);
    mkdir("sdmc:" LOG_DIR, 0777);
    threadOnException(onException, exceptionStack + sizeof(exceptionStack), &exceptionData);
    diagnosticsLog("START", "Game launched");
}
