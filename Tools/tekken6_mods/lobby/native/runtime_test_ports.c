/* Deliberately unusable test ports. CPU tests intercept these functions;
 * never link this file into a candidate game executable. */
#include "runtime.h"
#define UNUSED(x) (void)(x)
T6I32 t6_port_send(const T6Action *a){UNUSED(a);return -99;}
T6I32 t6_port_hold(T6Runtime *r,T6U32 why){UNUSED(r);UNUSED(why);return -99;}
T6I32 t6_port_disconnect(T6Runtime *r,T6U32 op){UNUSED(r);UNUSED(op);return -99;}
T6I32 t6_port_join(T6Runtime *r,const T6U8 g[8],T6U32 n,T6U32 op){UNUSED(r);UNUSED(g);UNUSED(n);UNUSED(op);return -99;}
T6I32 t6_port_start(T6Runtime *r,T6U32 epoch){UNUSED(r);UNUSED(epoch);return -99;}
T6I32 t6_port_rematch(T6Runtime *r,T6U32 epoch){UNUSED(r);UNUSED(epoch);return -99;}
T6I32 t6_port_main(T6Runtime *r,T6U32 why){UNUSED(r);UNUSED(why);return -99;}
T6I32 t6_port_offline(T6Runtime *r,T6I32 error){UNUSED(r);UNUSED(error);return -99;}
T6I32 t6_port_reject(T6Runtime *r,const T6U8 peer[6]){UNUSED(r);UNUSED(peer);return -99;}
