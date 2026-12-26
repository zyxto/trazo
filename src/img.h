#include <stdint.h>
typedef uint8_t u8;typedef uint16_t u16;typedef uint32_t u32;typedef uint64_t u64;
typedef struct{int w,h,kind,alpha;}ImgInfo; // size as seen, after EXIF rotation
int img_info(const u8*d,u32 n,ImgInfo*o);
int img_decode(const u8*d,u32 n,int shift,u8*mem,u64 cap,u32**px,int*w,int*h);
void img_inflate(const u8*d,u32 n,u8*o,u32 cap);
