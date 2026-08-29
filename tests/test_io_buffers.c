// Host-side tests for the file buffering added to speed up downloads.
//
// pkgi_setup_buffer()/pkgi_release_buffer() hand a stdio buffer to each open
// file and free it on close. Getting that wrong either leaks a buffer per
// download or, worse, lets two files share one. The logic is plain C, so it
// is mirrored here and exercised directly. Build with tests/run_tests.sh.

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

#define PKGI_COUNTOF(arr) (sizeof(arr)/sizeof(0[arr]))
#define PKGI_FILE_BUFFER_SIZE (64*1024)

// ---- mirrored from source/pkgi_psp.c ----------------------------------

static struct {
    FILE* file;
    char* buffer;
} g_file_buffers[4];

// Counts allocations so the tests can prove nothing leaks.
static int g_alloc_count;

static void pkgi_setup_buffer(FILE* fd)
{
    for (size_t i = 0; i < PKGI_COUNTOF(g_file_buffers); i++)
    {
        if (g_file_buffers[i].file != NULL) continue;

        char* buffer = malloc(PKGI_FILE_BUFFER_SIZE);
        if (!buffer) return;
        g_alloc_count++;

        if (setvbuf(fd, buffer, _IOFBF, PKGI_FILE_BUFFER_SIZE) != 0)
        {
            free(buffer);
            g_alloc_count--;
            return;
        }

        g_file_buffers[i].file = fd;
        g_file_buffers[i].buffer = buffer;
        return;
    }
}

static void pkgi_release_buffer(FILE* fd)
{
    for (size_t i = 0; i < PKGI_COUNTOF(g_file_buffers); i++)
    {
        if (g_file_buffers[i].file != fd) continue;

        free(g_file_buffers[i].buffer);
        g_alloc_count--;
        g_file_buffers[i].file = NULL;
        g_file_buffers[i].buffer = NULL;
        return;
    }
}

// pkgi_write(), as fixed
static int pkgi_write(void* f, const void* buffer, uint32_t size)
{
    if (size == 0) return 1;
    size_t written = fwrite(buffer, 1, size, (FILE*)f);
    return (written == size);
}

// ---- harness ----------------------------------------------------------

static int failures = 0;

static void check(int cond, const char* what)
{
    printf("  [%s] %s\n", cond ? "PASS" : "FAIL", what);
    if (!cond) failures++;
}

static char g_tmpdir[256];

static FILE* open_tmp(const char* name, const char* mode)
{
    char path[512];
    snprintf(path, sizeof(path), "%s/%s", g_tmpdir, name);
    return fopen(path, mode);
}

static void reset_state(void)
{
    memset(g_file_buffers, 0, sizeof(g_file_buffers));
    g_alloc_count = 0;
}

static void test_buffer_paired_with_file(void)
{
    printf("each open file gets its own buffer\n");
    reset_state();

    FILE* a = open_tmp("a.bin", "wb");
    FILE* b = open_tmp("b.bin", "wb");
    if (!a || !b) { check(0, "could not create temp files"); return; }

    pkgi_setup_buffer(a);
    pkgi_setup_buffer(b);

    check(g_alloc_count == 2, "two files hold two buffers");

    char* buf_a = NULL;
    char* buf_b = NULL;
    for (size_t i = 0; i < PKGI_COUNTOF(g_file_buffers); i++)
    {
        if (g_file_buffers[i].file == a) buf_a = g_file_buffers[i].buffer;
        if (g_file_buffers[i].file == b) buf_b = g_file_buffers[i].buffer;
    }
    check(buf_a && buf_b && buf_a != buf_b,
          "concurrent files never share a buffer");

    fclose(a); pkgi_release_buffer(a);
    fclose(b); pkgi_release_buffer(b);
    check(g_alloc_count == 0, "closing both files frees both buffers");
}

// pkg2iso.c reads the pkg while writing the iso, so an open/close cycle must
// not strand a slot.
static void test_repeated_cycles_do_not_leak(void)
{
    printf("repeated open/close cycles do not leak slots\n");
    reset_state();

    int ok = 1;
    for (int i = 0; i < 32; i++)
    {
        FILE* f = open_tmp("cycle.bin", "wb");
        if (!f) { ok = 0; break; }
        pkgi_setup_buffer(f);
        if (g_alloc_count != 1) ok = 0;
        fclose(f);
        pkgi_release_buffer(f);
        if (g_alloc_count != 0) ok = 0;
    }
    check(ok, "32 open/close cycles keep the table balanced");
    check(g_alloc_count == 0, "no buffer survives the loop");

    int slots_free = 1;
    for (size_t i = 0; i < PKGI_COUNTOF(g_file_buffers); i++)
        if (g_file_buffers[i].file != NULL) slots_free = 0;
    check(slots_free, "every slot is released");
}

// More concurrent files than slots must degrade to unbuffered, not corrupt.
static void test_exhausted_table_is_safe(void)
{
    printf("running out of slots degrades safely\n");
    reset_state();

    FILE* files[6];
    size_t n = PKGI_COUNTOF(files);
    for (size_t i = 0; i < n; i++)
    {
        char name[32];
        snprintf(name, sizeof(name), "many%zu.bin", i);
        files[i] = open_tmp(name, "wb");
        if (files[i]) pkgi_setup_buffer(files[i]);
    }

    check(g_alloc_count == (int)PKGI_COUNTOF(g_file_buffers),
          "allocations stop at the table size");

    // the unbuffered files must still be writable
    int writable = 1;
    for (size_t i = 0; i < n; i++)
        if (files[i] && !pkgi_write(files[i], "test", 4)) writable = 0;
    check(writable, "files past the table limit still write correctly");

    for (size_t i = 0; i < n; i++)
        if (files[i]) { fclose(files[i]); pkgi_release_buffer(files[i]); }
    check(g_alloc_count == 0, "cleanup releases every tracked buffer");
}

// Releasing a file that was never tracked must be a no-op.
static void test_release_untracked_is_noop(void)
{
    printf("releasing an untracked file is harmless\n");
    reset_state();

    FILE* tracked = open_tmp("tracked.bin", "wb");
    FILE* untracked = open_tmp("untracked.bin", "wb");
    if (!tracked || !untracked) { check(0, "could not create temp files"); return; }

    pkgi_setup_buffer(tracked);
    check(g_alloc_count == 1, "only the tracked file allocated");

    pkgi_release_buffer(untracked);
    check(g_alloc_count == 1, "releasing an untracked file frees nothing");

    fclose(tracked); pkgi_release_buffer(tracked);
    fclose(untracked);
    check(g_alloc_count == 0, "the tracked buffer is still freed correctly");
}

// A zero length write is legitimate: curl may call the callback with 0 bytes.
static void test_zero_length_write(void)
{
    printf("a zero length write is not an error\n");
    reset_state();

    FILE* f = open_tmp("zero.bin", "wb");
    if (!f) { check(0, "could not create temp file"); return; }
    pkgi_setup_buffer(f);

    check(pkgi_write(f, "", 0) == 1, "writing 0 bytes reports success");
    check(pkgi_write(f, "abcd", 4) == 1, "a normal write still succeeds");

    fclose(f); pkgi_release_buffer(f);

    // regression guard: the old fwrite(buf, size, 1, f) returned 0 for size 0
    FILE* g = open_tmp("zero2.bin", "wb");
    if (!g) { check(0, "could not create temp file"); return; }
    size_t old_style = fwrite("", 0, 1, g);
    check(old_style == 0,
          "regression guard: the old form reported failure on a 0 byte write");
    fclose(g);
}

// Buffering must not change what ends up on disk.
static void test_buffering_preserves_content(void)
{
    printf("buffered writes produce identical file content\n");
    reset_state();

    const char* payload = "the quick brown fox jumps over the lazy dog";
    size_t len = strlen(payload);

    FILE* f = open_tmp("content.bin", "wb");
    if (!f) { check(0, "could not create temp file"); return; }
    pkgi_setup_buffer(f);

    // write in small pieces, the way the curl callback does
    int ok = 1;
    for (size_t i = 0; i < len; i++)
        if (!pkgi_write(f, payload + i, 1)) ok = 0;
    check(ok, "every chunk reports success");

    fclose(f);
    pkgi_release_buffer(f);

    FILE* r = open_tmp("content.bin", "rb");
    if (!r) { check(0, "could not reopen temp file"); return; }
    char readback[128];
    memset(readback, 0, sizeof(readback));
    size_t got = fread(readback, 1, sizeof(readback) - 1, r);
    fclose(r);

    check(got == len, "the file is exactly as long as what was written");
    check(strcmp(readback, payload) == 0, "the content round trips intact");
}


int main(void)
{
    printf("pkgi-psp file buffering tests\n\n");

    const char* tmp = getenv("PKGI_TEST_TMPDIR");
    snprintf(g_tmpdir, sizeof(g_tmpdir), "%s", tmp ? tmp : ".");

    test_buffer_paired_with_file();
    test_repeated_cycles_do_not_leak();
    test_exhausted_table_is_safe();
    test_release_untracked_is_noop();
    test_zero_length_write();
    test_buffering_preserves_content();

    printf("\n%s\n", failures ? "FAILURES" : "all tests passed");
    return failures ? 1 : 0;
}
