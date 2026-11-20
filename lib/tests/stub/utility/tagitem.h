#ifndef UTILITY_TAGITEM_H
#define UTILITY_TAGITEM_H
#include <exec/types.h>
typedef ULONG Tag;
struct TagItem { Tag ti_Tag; ULONG ti_Data; };
#define TAG_DONE 0u
#define TAG_END 0u
#define TAG_IGNORE 1u
#define TAG_MORE 2u
#define TAG_SKIP 3u
#define TAG_USER 0x80000000u
#endif
