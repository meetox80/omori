#ifndef TB_PORTMASTER_H
#define TB_PORTMASTER_H

#include "util.h"

#define PORTMASTER_SCRIPT "OMORI.sh"

int portmaster_elf_check(const uint8_t* d, size_t len);
int portmaster_write_program(const char* path, const void* data, size_t len);
int portmaster_write(const char* out, const Buf* engine, const Buf* cover);

#endif
