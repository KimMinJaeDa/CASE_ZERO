#ifndef EVIDENCE_H
#define EVIDENCE_H

/* 증거 관리 초기화 및 종료 */
int evidence_init(void);
void evidence_cleanup(void);

/* 증거 등록 및 확인 */
int evidence_register(const char *evidence_id);
int evidence_is_complete(void);

#endif
