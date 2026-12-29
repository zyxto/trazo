// The built-in fonts: see type.c. Faces are numbered as in font(): Inter 400, 600, 800, JetBrains Mono, Instrument Serif
#define NG 592 // most letters in a face, places in its cmap, and room for its kerning and its drawings
#define NCP 544
enum{CMAP=32,HMTX=CMAP+16+12*NCP,LOCA=HMTX+4*NG,KERN=LOCA+4*NG+4,GLYF=KERN+26000,FACE=GLYF+53200}; // where each table starts
extern u8 face[5][FACE];
int open_face(int fi); // makes everything but the drawings, and says how many letters there are
void grow(int fi,int g); // draws the letters up to that one
