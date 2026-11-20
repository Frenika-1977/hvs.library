/* Automatically generated header (sfdc 1.11e)! Do not edit! */

#ifndef PROTO_HVS_H
#define PROTO_HVS_H

#include <clib/hvs_protos.h>

#ifndef _NO_INLINE
# if defined(__GNUC__)
#  ifdef __AROS__
#   include <defines/hvs.h>
#  else
#   include <inline/hvs.h>
#  endif
# else
#  include <pragmas/hvs_pragmas.h>
# endif
#endif /* _NO_INLINE */

#ifdef __amigaos4__
# include <interfaces/hvs.h>
# ifndef __NOGLOBALIFACE__
   extern struct HVSIFace *IHVS;
# endif /* __NOGLOBALIFACE__*/
#endif /* !__amigaos4__ */
#ifndef __NOLIBBASE__
  extern struct Library *
# ifdef __CONSTLIBBASEDECL__
   __CONSTLIBBASEDECL__
# endif /* __CONSTLIBBASEDECL__ */
  HVSBase;
#endif /* !__NOLIBBASE__ */

#endif /* !PROTO_HVS_H */
