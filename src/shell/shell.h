#ifndef CASE01_SHELL_H
#define CASE01_SHELL_H

/* Run the sandboxed investigation shell; return 0 on exit and -1 if its root cannot open. */
int shell_run(const char *case_directory);

#endif
