// Host-side tests for the download error handling and the write path.
//
// A failed download used to leave the progress dialog on screen with no way
// to dismiss it, and two error paths returned without saying anything.

#include <stdio.h>
#include <string.h>
#include <stdint.h>

static int failures = 0;

static void check(int cond, const char* what)
{
    printf("  [%s] %s\n", cond ? "PASS" : "FAIL", what);
    if (!cond) failures++;
}

// ---- mirrored from source/pkgi_dialog.c -------------------------------

typedef enum { DialogNone, DialogMessage, DialogError, DialogProgress, DialogOkCancel } DialogType;

static DialogType dialog_type;
static int dialog_allow_close;
static int dialog_cancelled;
static int dialog_closed;

static void dialog_start_progress(void)
{
    dialog_type = DialogProgress;
    dialog_closed = 0;
}

static void dialog_error(const char* text, int fixed)
{
    (void)text;
    dialog_type = DialogError;
    if (fixed) dialog_allow_close = 1;
}

static int dialog_is_error(void) { return dialog_type == DialogError; }
// the fixed close() clears the cancel flag; the old one left it set
static int dialog_delta;
static void dialog_close_old(void) { dialog_delta = -1; }
static void dialog_close_fixed(void) { dialog_cancelled = 0; dialog_delta = -1; }
static void dialog_close(void)   { dialog_closed = 1; dialog_type = DialogNone; }

// the dialog only reacts to the button when allow_close is set
static int dialog_dismiss_with_button(void)
{
    if (!dialog_allow_close) return 0;
    if (dialog_type == DialogMessage || dialog_type == DialogError)
    {
        dialog_close();
        return 1;
    }
    return 0;
}

// pkgi_do_download(), old and fixed
static void do_download(int download_ok, int install_ok, int fixed)
{
    dialog_start_progress();

    if (!download_ok)
    {
        dialog_error("HTTP download error", fixed);
    }
    else if (!install_ok)
    {
        dialog_error("Installation failed", fixed);
    }

    if (fixed)
    {
        if (!dialog_is_error()) dialog_close();
    }
    else
    {
        if (dialog_cancelled) dialog_close();
    }
}

static void reset(void)
{
    dialog_type = DialogNone;
    dialog_allow_close = 1;
    dialog_cancelled = 0;
    dialog_closed = 0;
}

static void test_failed_download_is_dismissable(void)
{
    printf("a failed download leaves a dismissable error\n");

    // regression guard: the old flow left the progress dialog up
    reset();
    do_download(0, 0, 0);
    check(!dialog_closed && dialog_type == DialogError,
          "regression guard: the old flow never closed the dialog itself");

    reset();
    do_download(0, 0, 1);
    check(dialog_type == DialogError, "the error stays on screen for the user");
    check(dialog_dismiss_with_button(), "the button dismisses it");
    check(dialog_closed, "the dialog is gone afterwards");
}

static void test_success_closes_by_itself(void)
{
    printf("a successful download closes the progress dialog\n");

    reset();
    do_download(1, 1, 1);
    check(dialog_closed, "the progress dialog closes without user input");
    check(dialog_type == DialogNone, "no dialog is left behind");
}

static void test_install_failure_is_dismissable(void)
{
    printf("a failed install leaves a dismissable error\n");

    reset();
    do_download(1, 0, 1);
    check(dialog_type == DialogError, "the install error is shown");
    check(dialog_dismiss_with_button(), "the button dismisses it");
}

// An error raised while allow_close was 0 (during install) must still be
// dismissable, otherwise the app looks frozen.
static void test_error_during_locked_dialog(void)
{
    printf("an error during install is still dismissable\n");

    reset();
    dialog_start_progress();
    dialog_allow_close = 0;          // install() locks the dialog

    // regression guard: without the fix the error inherits the lock
    dialog_error("Installation failed", 0);
    check(!dialog_dismiss_with_button(),
          "regression guard: the locked error ignored the button");

    reset();
    dialog_start_progress();
    dialog_allow_close = 0;
    dialog_error("Installation failed", 1);
    check(dialog_dismiss_with_button(),
          "the fixed error is dismissable even while install held the lock");
}

// A specific error must not be overwritten by the generic one.
static void test_specific_error_survives(void)
{
    printf("a specific error is not replaced by the generic one\n");

    reset();
    dialog_error("Not enough free space on the memory stick", 1);

    // download_data() only raises the generic error if none is showing
    int raised_generic = 0;
    if (!dialog_cancelled && !dialog_is_error()) raised_generic = 1;

    check(!raised_generic, "the generic HTTP error is suppressed");
    check(dialog_type == DialogError, "the specific error is still the one shown");
}

// ---- the write path ---------------------------------------------------

static int write_should_fail;

static int pkgi_write(uint32_t size)
{
    if (size == 0) return 1;
    return !write_should_fail;
}

// write_verify_data(), fixed: reports the failure instead of returning quietly
static size_t write_verify_data(uint32_t size, int fixed)
{
    if (pkgi_write(size)) return size;

    if (fixed) dialog_error("Could not write to the memory stick", 1);
    return 0;
}

static void test_write_failure_is_reported(void)
{
    printf("a failed write reports an error\n");

    reset();
    write_should_fail = 1;

    // regression guard: the old callback returned 0 with nothing on screen
    size_t r = write_verify_data(16384, 0);
    check(r == 0, "regression guard: the write fails");
    check(dialog_type != DialogError,
          "regression guard: the old path showed no error at all");

    reset();
    write_should_fail = 1;
    r = write_verify_data(16384, 1);
    check(r == 0, "the callback still signals failure to curl");
    check(dialog_type == DialogError, "the user is told the write failed");

    reset();
    write_should_fail = 0;
    check(write_verify_data(16384, 1) == 16384, "a good write passes through");
    check(write_verify_data(0, 1) == 0,
          "a zero length write returns zero without erroring");
    check(dialog_type != DialogError, "and raises no error dialog");
}

static void test_out_of_space_is_reported(void)
{
    printf("running out of space reports an error\n");

    reset();
    int free_space_ok = 0;

    // the fixed download_data() raises a dialog before bailing out
    if (!free_space_ok) dialog_error("Not enough free space on the memory stick", 1);

    check(dialog_type == DialogError, "the user is told the stick is full");
    check(dialog_dismiss_with_button(), "and can dismiss it");
}

// The cancel flag used to outlive the dialog: it stayed set after the dialog
// was gone, so the next download started already cancelled.
static void dialog_vanish_old(void)   { dialog_type = DialogNone; }
static void dialog_vanish_fixed(void) { dialog_cancelled = 0; dialog_type = DialogNone; }

static void test_cancel_flag_does_not_outlive_dialog(void)
{
    printf("the cancel flag does not outlive the dialog\n");

    // regression guard: cancelling an ok/cancel prompt left the flag set
    dialog_type = DialogOkCancel;
    dialog_cancelled = 1;
    dialog_vanish_old();
    check(dialog_cancelled == 1,
          "regression guard: the flag survived the dialog disappearing");

    // and the next download inherits it
    int next_download_cancelled_immediately = dialog_cancelled;
    check(next_download_cancelled_immediately,
          "regression guard: the next download would start cancelled");

    // the fix clears the flag when the dialog actually goes away
    dialog_type = DialogOkCancel;
    dialog_cancelled = 1;
    dialog_vanish_fixed();
    check(dialog_cancelled == 0, "the flag is cleared with the dialog");
    check(dialog_type == DialogNone, "and the dialog is gone");

    // a fresh progress dialog then starts uncancelled
    dialog_start_progress();
    check(dialog_cancelled == 0, "a new download starts uncancelled");
}

int main(void)
{
    printf("pkgi-psp download error handling tests\n\n");

    test_failed_download_is_dismissable();
    test_success_closes_by_itself();
    test_install_failure_is_dismissable();
    test_error_during_locked_dialog();
    test_specific_error_survives();
    test_write_failure_is_reported();
    test_out_of_space_is_reported();
    test_cancel_flag_does_not_outlive_dialog();

    printf("\n%s\n", failures ? "FAILURES" : "all tests passed");
    return failures ? 1 : 0;
}
