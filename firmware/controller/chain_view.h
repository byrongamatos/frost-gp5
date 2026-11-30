#ifndef FROST_CHAIN_VIEW_H
#define FROST_CHAIN_VIEW_H
/* Home-screen signal chain in three sizes (GLOBAL SETTINGS -> DISPLAY ->
 * SIGNAL CHAIN). SMALL: every block in a 3x3 grid. MEDIUM: the 2x3 grid,
 * one page of six blocks at a time (PARA selection scrolls the pages). LARGE:
 * the selected block large in the centre, its neighbours either side, page
 * dots below. All blocks have rounded corners. Works for any block count up
 * to FROST_CHAIN_VIEW_MAX. Needs pixel/rect/line/text/length (draw.h), the
 * colours BG/INK/FOCUS/WIRE/MUTED, effect_color() and the control catalog. */
enum { FROST_CHAIN_SMALL, FROST_CHAIN_MEDIUM, FROST_CHAIN_LARGE, FROST_CHAIN_SIZES };
#define FROST_CHAIN_VIEW_MAX 9u
typedef struct {
    const uint8_t *types,*enabled,*order;   /* per stable slot id; order[position] = slot id */
    unsigned count,selected;                 /* blocks, selected slot id */
} FrostChainShow;
static void text_big(int x,int y,const char *str,uint16_t color,int scale)
{
    for(;*str;++str,x+=6*scale){unsigned c=(unsigned char)*str,col,row;int a,b;if(c>='a' && c<='z')c-=32;if(c<32 || c>90)continue;
        for(col=0;col<5;++col)for(row=0;row<7;++row)if(frost_font[c-32][col]&(1u<<row))
            for(a=0;a<scale;++a)for(b=0;b<scale;++b)pixel(x+(int)col*scale+a,y+(int)row*scale+b,color);}
}
static void text_bold(int x,int y,const char *str,uint16_t color)
{
    for(;*str;++str,x+=7){unsigned c=(unsigned char)*str,col,row;
        if(c>='a' && c<='z')c-=32;if(c<32 || c>90)continue;
        for(col=0;col<5;++col)for(row=0;row<7;++row)if(frost_font[c-32][col]&(1u<<row)){
            pixel(x+(int)col,y+(int)row,color);pixel(x+(int)col+1,y+(int)row,color);
        }
    }
}
/* Corner inset of row j (0 = the edge row) for radius r: a quarter circle. */
static int chain_inset(int j,int r)
{int d=2*(r-j)-1,s=0;if(j>=r)return 0;while(4*(s+1)*(s+1)<=4*r*r-d*d)++s;return r-s;}
static void round_fill(int x,int y,int w,int h,int r,uint16_t color)
{int j;for(j=0;j<h;++j){int k=chain_inset(j<h-1-j?j:h-1-j,r);rect(x+k,y+j,w-2*k,1,color);}}
/* A rounded box: edge colour, then the fill inside it (edge one pixel wide). */
static void round_box(int x,int y,int w,int h,int r,uint16_t fill,uint16_t edge)
{round_fill(x,y,w,h,r,edge);round_fill(x+1,y+1,w-2,h-2,r>1?r-1:0,fill);}
static uint16_t chain_dim(uint16_t c)   /* half brightness, either RGB565 byte order */
{
#ifdef UI_PANEL
    c=(uint16_t)((c>>8)|(c<<8));
#endif
    c=(uint16_t)((c>>1)&0x7befu);
#ifdef UI_PANEL
    c=(uint16_t)((c>>8)|(c<<8));
#endif
    return c;
}
#define CHAIN_DOT COLOR(58,72,92)
/* A round 5x5 dot. */
static void chain_dot(int x,int y,uint16_t color)
{rect(x+1,y,3,1,color);rect(x,y+1,5,3,color);rect(x+1,y+4,3,1,color);}
static unsigned chain_position(const FrostChainShow *v,unsigned slot)
{unsigned i;for(i=0;i<v->count;++i)if(v->order[i]==slot)return i;return 0;}
/* One block in a grid: rounded box, focus ring when selected, bold short name. */
static void chain_grid_block(const FrostChainShow *v,unsigned slot,int x,int y,int w,int h)
{
    unsigned type=v->types[slot],empty=type==FROST_EMPTY,on=!empty && v->enabled[slot];
    uint16_t color=empty?WIRE:effect_color(type);const char *name=frost_control_find(type)->short_name;
    if(slot==v->selected){round_fill(x-3,y-3,w+6,h+6,5,FOCUS);round_fill(x-1,y-1,w+2,h+2,4,BG);}
    round_box(x,y,w,h,3,on?color:BG,color);
    text_bold(x+(w-(int)length(name)*7+1)/2,y+(h-7)/2,name,on?BG:MUTED);
}
static void chain_small(const FrostChainShow *v)
{
    /* Snake order: row 0 left to right, row 1 right to left, row 2 left to right. */
    static const int xs[3]={3,57,111},ys[3]={15,34,53};unsigned i;
    for(i=0;i<v->count && i<9u;++i){
        unsigned row=i/3u,col=row&1u?2u-i%3u:i%3u;int x=xs[col],y=ys[row];
        if(i+1u<v->count && i%3u!=2u){int a=row&1u?x-8:x+46,b=row&1u?x-1:x+53;arrow(row&1u?b:a,y+7,row&1u?a:b,y+7);}
        if(i+1u<v->count && i%3u==2u)line(x+22,y+16,x+22,y+18,WIRE);
        chain_grid_block(v,v->order[i],x,y,46,15);
    }
}
static void chain_medium(const FrostChainShow *v)
{
    static const int xy[6][2]={{3,16},{57,16},{111,16},{111,46},{57,46},{3,46}};
    unsigned page=chain_position(v,v->selected)/6u,pages=(v->count+5u)/6u,first=page*6u,i;
    for(i=0;i<6u && first+i<v->count;++i){
        unsigned last=first+i+1u>=v->count;
        if(!last){
            if(i==0)arrow(49,27,56,27);else if(i==1)arrow(103,27,110,27);else if(i==2)arrow(134,38,134,45);
            else if(i==3)arrow(110,57,103,57);else if(i==4)arrow(56,57,49,57);
        }
        chain_grid_block(v,v->order[first+i],xy[i][0],xy[i][1],46,22);
    }
    for(i=0;pages>1u && i<pages;++i)chain_dot(151-(int)(pages-1u-i)*7,73,i==page?INK:CHAIN_DOT);   /* page dots, footer right */
}
/* Short category label for the side blocks of the LARGE view. */
static const char *chain_category_short(unsigned type)
{
    static const char *const s[FROST_CATEGORIES]={"OD","DIST","DLY","REV","MOD","DYN","UTIL","AMP","PITCH"};
    return type==FROST_IR?"IR":s[frost_type_category(type)];
}
static const char *chain_category_long(unsigned type)
{
    static const char *const s[FROST_CATEGORIES]={"OVERDRIVE","DISTORTION","DELAY","REVERB","MODULATION","DYNAMICS","UTILITY","AMP","PITCH"};
    return type==FROST_IR?"CAB IR":s[frost_type_category(type)];
}
static void chain_large_side(const FrostChainShow *v,unsigned slot,int x)
{
    unsigned type=v->types[slot],empty=type==FROST_EMPTY,on=!empty && v->enabled[slot];
    uint16_t color=empty?WIRE:effect_color(type);
    if(empty){round_box(x,23,30,24,4,BG,SELECTION);return;}
    round_box(x,23,30,24,4,on?chain_dim(color):BG,on?chain_dim(color):color);
    {const char *t=chain_category_short(type);text(x+(30-(int)length(t)*6+1)/2,32,t,on?INK:MUTED);}
}
static void chain_large(const FrostChainShow *v)
{
    unsigned pos=chain_position(v,v->selected),slot=v->selected,type=v->types[slot],empty=type==FROST_EMPTY,on=!empty && v->enabled[slot],i;
    uint16_t color=empty?WIRE:effect_color(type);
    if(pos>0u){line(34,35,39,35,MUTED);chain_large_side(v,v->order[pos-1u],3);}
    if(pos+1u<v->count){line(120,35,125,35,MUTED);chain_large_side(v,v->order[pos+1u],127);}
    round_fill(39,14,82,42,6,INK);                       /* white frame */
    round_box(41,16,78,38,5,empty?BG:on?color:BG,empty?WIRE:on?color:color);
    if(empty)text(80-(5*6-1)/2,31,"EMPTY",MUTED);
    else {
        const char *cat=chain_category_long(type),*name=frost_control_find(type)->short_name;uint16_t ink=on?BG:MUTED;
        int n=(int)length(name);
        text(80-((int)length(cat)*6-1)/2,21,cat,ink);
        if(n*12-2<=74)text_big(80-(n*12-2)/2,33,name,ink,2);else text_bold(80-(n*7-1)/2,36,name,ink);
    }
    {   /* page dots: one per block, the selected one white */
        int w=(int)v->count*9-4,x0=80-w/2;
        for(i=0;i<v->count;++i)chain_dot(x0+(int)i*9,61,i==pos?INK:CHAIN_DOT);
    }
}
/* Draws the chain area (rows 13..69); the caller draws the title row and the footer. */
static void chain_view_draw(const FrostChainShow *v,unsigned size)
{
    if(size==FROST_CHAIN_SMALL)chain_small(v);
    else if(size==FROST_CHAIN_LARGE)chain_large(v);
    else chain_medium(v);
}
#endif
