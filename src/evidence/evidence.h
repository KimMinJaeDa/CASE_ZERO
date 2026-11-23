#ifndef EVIDENCE_H
#define EVIDENCE_H

#include "evidence_policy.h"

int evidence_init(void);
int evidence_register(const char *evidence_id);
int evidence_is_registered(const char *evidence_id);
int evidence_is_complete(void);
void evidence_cleanup(void);

#endif
