#include "cul_tcp_validate.h"

int cul_tcp_command_valid(const char *line)
{
  return cul_tcp_command_valid_inline(line);
}
