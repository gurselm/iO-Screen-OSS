#pragma once

/* Read-only statistics page and data on port 80, behind a password. Until
 * one is set (tools/box.py web-password) nothing is shown. */
void web_start(void);
/* Saves the password. */
void web_set_password(const char *pass);
