#pragma once

#define TT_NONCOPYABLE(TypeName) \
  TypeName(TypeName const&) = delete; \
  TypeName& operator=(TypeName const&) = delete
