#include "evidence.h"

#include <string.h>

/* Local evidence registry (B). Holds only IDs Guardian has accepted. */
static int registered[EVIDENCE_REQUIRED_COUNT];
static int initialized;

static int find_index(const char *evidence_id)
{
    if (!evidence_id) return -1;
    for (int i = 0; i < EVIDENCE_REQUIRED_COUNT; ++i)
        if (strcmp(EVIDENCE_REQUIRED[i].id, evidence_id) == 0) return i;
    return -1;
}

int evidence_init(void)
{
    memset(registered, 0, sizeof(registered));
    initialized = 1;
    return 0;
}

int evidence_register(const char *evidence_id)
{
    int index = find_index(evidence_id);
    if (!initialized || index < 0) return -1;
    if (registered[index]) return 0;
    registered[index] = 1;
    return 1;
}

int evidence_is_registered(const char *evidence_id)
{
    int index = find_index(evidence_id);
    if (index < 0) return -1;
    return registered[index] ? 1 : 0;
}

int evidence_is_complete(void)
{
    for (int i = 0; i < EVIDENCE_REQUIRED_COUNT; ++i)
        if (!registered[i]) return 0;
    return 1;
}

void evidence_cleanup(void)
{
    memset(registered, 0, sizeof(registered));
    initialized = 0;
}
