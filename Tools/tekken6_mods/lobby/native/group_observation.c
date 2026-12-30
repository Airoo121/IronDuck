#include "protocol.h"
typedef T6I32 (*StateCall)(T6I32 *);
typedef T6I32 (*ParameterCall)(T6U8 *);

/* Requires the reversible GetParameter import extension. This standalone
 * component is not installed in TEST37. Both status checks and the actual
 * parameter name are needed; a requested connection name is insufficient.
 */
T6I32 t6_read_actual_group(T6U8 out[8],T6U32 *out_length) {
    T6U8 parameter[148];T6U32 i,length=0,saw_zero=0;
    T6I32 status=-1,result;
    if(!out || !out_length)return T6_ERR_ARGUMENT;
    result=((StateCall)0x08B89198u)(&status);
    if(result<0)return result;
    if(status!=1)return T6_IGNORED;
    result=((ParameterCall)0x08C7F038u)(parameter);
    if(result<0)return result;
    status=-1;result=((StateCall)0x08B89198u)(&status);
    if(result<0)return result;
    if(status!=1)return T6_IGNORED;
    for(i=0;i<8;++i) {
        T6U8 ch=parameter[4+i];
        if(!ch){saw_zero=1;continue;}
        if(saw_zero || !((ch>='A'&&ch<='Z') || (ch>='a'&&ch<='z') || (ch>='0'&&ch<='9')))
            return T6_ERR_ARGUMENT;
        ++length;
    }
    /* Stock PPSSPP can clear the group name before GetState changes from
     * connected during an intentional disconnect. This is no completed
     * observation, rather than a malformed group or permission to start. */
    if(!length)return T6_IGNORED;
    for(i=0;i<8;++i)out[i]=parameter[4+i];
    *out_length=length;return T6_OK;
}
