/* tjpgdcnf.h — our configuration of TJpgDec (third_party/tjpgd, used by os/jpeg.c). */
#ifndef PDA_TJPGDCNF_H
#define PDA_TJPGDCNF_H

#define JD_SZBUF      1024 /* stream input buffer */
#define JD_FORMAT     2    /* output: 8-bit greyscale (the screen is black and white) */
#define JD_USE_SCALE  1    /* decode at 1/1, 1/2, 1/4 or 1/8 size */
#define JD_TBLCLIP    1
#define JD_FASTDECODE 2    /* lookup tables: 6 KB more PSRAM while decoding, a sixth fewer instructions */

#endif
