/* 编译期卡尺寸: 上位机 Protocol.h 必须一致 */
#include "jy1_proto.h"
typedef char jy1_assert_done [(sizeof(jy1_p_done_t)  == 8)  ? 1 : -1];
typedef char jy1_assert_ack  [(sizeof(jy1_p_ack_t)   == 4)  ? 1 : -1];
