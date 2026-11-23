#ifndef EVIDENCE_POLICY_H
#define EVIDENCE_POLICY_H

/* Size of every evidence ID buffer, including the terminating NUL. */
#define EVIDENCE_ID_MAX 16

#define EVIDENCE_REQUIRED_COUNT 3

/* Submitted for a file that is not E-01..E-03 (9.2). Never stored. */
#define EVIDENCE_ID_NONE "NONE"

typedef struct {
    const char *id;     /* e.g. "E-01" */
    const char *title;  /* display title from story.md §6.2 */
} EvidencePolicyEntry;

static const EvidencePolicyEntry EVIDENCE_REQUIRED[EVIDENCE_REQUIRED_COUNT] = {
    { "E-01", "Guardian 접근 및 삭제 시도 로그" },
    { "E-02", "감사 보고서 수정 기록" },
    { "E-03", "현관 스마트 도어락 로그" },
};

#endif
