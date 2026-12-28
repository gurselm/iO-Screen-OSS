/* Host test for the web page's password check. */
#undef NDEBUG
#include <assert.h>
#include <stdio.h>
#include "auth.h"

int main(void)
{
    assert(auth_ok("Basic dXNlcjpodW50ZXIyMg==", "hunter22"));      /* user:hunter22 */
    assert(auth_ok("basic Omh1bnRlcjIy", "hunter22"));              /* :hunter22 */
    assert(auth_ok("Basic dTphOmI6Yw==", "a:b:c"));                 /* u:a:b:c */
    assert(auth_ok("Basic dTrFn2lmcmUxMjM=", "\xC5\x9Fifre123"));   /* u:şifre123 */
    assert(!auth_ok("Basic dXNlcjpodW50ZXIyMg==", "hunter23"));
    assert(!auth_ok("Basic dXNlcjpodW50ZXIyMg==", "hunter2"));
    assert(!auth_ok("Basic dXNlcjpodW50ZXIyMg==", "hunter22x"));
    assert(!auth_ok("Basic dTphYWFh", "aa"));                       /* repeats of it */
    assert(!auth_ok("Basic dXNlcjo=", "hunter22"));                 /* empty */
    assert(!auth_ok("Basic dXNlcjo=", ""));                         /* none set */
    assert(!auth_ok("Basic aHVudGVyMjI=", "hunter22"));             /* no colon */
    assert(!auth_ok("Basic !!!!", "hunter22"));
    assert(!auth_ok("Bearer hunter22", "hunter22"));
    assert(!auth_ok("", "hunter22") && !auth_ok(NULL, "hunter22"));
    char big[600] = "Basic ";
    for (int i = 6; i < 599; i++) big[i] = 'A';
    assert(!auth_ok(big, "hunter22"));
    puts("auth: all tests passed");
    return 0;
}
