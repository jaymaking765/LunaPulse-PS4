#include <SDL.h>
#include <stdint.h>
#include <stdio.h>

#define SCREEN_W 1920
#define SCREEN_H 1080
#define NAV_COUNT 5

static const char *nav_labels[NAV_COUNT]={"HOME","BROWSE","SCHEDULE","COMMUNITY","PROFILE"};
static int selected_nav=0;
static int running=1;
static SDL_GameController *controller=NULL;
static Uint32 last_move=0;

static void fill(SDL_Renderer *r,int x,int y,int w,int h,Uint8 red,Uint8 green,Uint8 blue){
 SDL_SetRenderDrawColor(r,red,green,blue,255);SDL_Rect q={x,y,w,h};SDL_RenderFillRect(r,&q);
}
static const uint8_t *letter(char c){
 static const uint8_t z[7]={0,0,0,0,0,0,0};
 static const uint8_t f[26][7]={
 {14,17,17,31,17,17,17},{30,17,17,30,17,17,30},{14,17,16,16,16,17,14},{30,17,17,17,17,17,30},{31,16,16,30,16,16,31},{31,16,16,30,16,16,16},{14,17,16,23,17,17,15},{17,17,17,31,17,17,17},{14,4,4,4,4,4,14},{7,2,2,2,18,18,12},{17,18,20,24,20,18,17},{16,16,16,16,16,16,31},{17,27,21,21,17,17,17},{17,25,21,19,17,17,17},{14,17,17,17,17,17,14},{30,17,17,30,16,16,16},{14,17,17,17,21,18,13},{30,17,17,30,20,18,17},{15,16,16,14,1,1,30},{31,4,4,4,4,4,4},{17,17,17,17,17,17,14},{17,17,17,17,17,10,4},{17,17,17,21,21,21,10},{17,17,10,4,10,17,17},{17,17,10,4,4,4,4},{31,1,2,4,8,16,31}};
 static const uint8_t digits[10][7]={{14,17,19,21,25,17,14},{4,12,4,4,4,4,14},{14,17,1,2,4,8,31},{30,1,1,14,1,1,30},{2,6,10,18,31,2,2},{31,16,16,30,1,1,30},{14,16,16,30,17,17,14},{31,1,2,4,8,8,8},{14,17,17,14,17,17,14},{14,17,17,15,1,1,14}};
 if(c>='A'&&c<='Z')return f[c-'A'];if(c>='a'&&c<='z')return f[c-'a'];if(c>='0'&&c<='9')return digits[c-'0'];return z;
}
static void draw_text(SDL_Renderer *r,int x,int y,const char *s,int scale,Uint8 cr,Uint8 cg,Uint8 cb){
 SDL_SetRenderDrawColor(r,cr,cg,cb,255);
 while(*s){const uint8_t *g=letter(*s++);for(int yy=0;yy<7;yy++)for(int xx=0;xx<5;xx++)if(g[yy]&(1<<(4-xx))){SDL_Rect p={x+xx*scale,y+yy*scale,scale,scale};SDL_RenderFillRect(r,&p);}x+=6*scale;}
}
static void draw_ui(SDL_Renderer *r){
 fill(r,0,0,SCREEN_W,SCREEN_H,11,13,18);fill(r,0,0,286,SCREEN_H,14,17,24);fill(r,284,0,2,SCREEN_H,30,39,53);
 draw_text(r,48,55,"LUNAPULSE",4,242,247,255);draw_text(r,65,120,"YOUR ANIME UNIVERSE",1,0,168,255);
 for(int i=0;i<NAV_COUNT;i++){int y=220+i*78;if(i==selected_nav){fill(r,22,y-18,240,58,7,51,78);fill(r,22,y-18,4,58,0,168,255);}draw_text(r,65,y,nav_labels[i],2,i==selected_nav?245:132,i==selected_nav?249:145,i==selected_nav?255:163);}
 draw_text(r,350,65,"YOUR UNIVERSE  /  HOME",2,151,164,182);
 fill(r,350,125,1510,420,19,29,45);fill(r,350,125,8,420,0,168,255);
 draw_text(r,405,190,"FEATURED UNIVERSE",2,0,168,255);draw_text(r,405,260,"FIND YOUR NEXT WORLD",5,245,247,252);
 draw_text(r,410,350,"DISCOVER STORIES WORTH GETTING LOST IN",2,165,177,195);
 fill(r,405,420,230,62,0,125,205);draw_text(r,440,442,"EXPLORE ANIME",2,255,255,255);
 draw_text(r,350,610,"TRENDING NOW",3,244,247,252);
 for(int i=0;i<5;i++){int x=350+i*300;fill(r,x,675,260,315,20,29,43);fill(r,x,675,260,5,i==0?0:30,i==0?168:47,i==0?255:64);draw_text(r,x+20,720,"ANIME PICK",2,220,230,243);draw_text(r,x+20,950,"OPEN DETAILS",1,0,168,255);}
 fill(r,350,1020,1510,2,36,45,59);draw_text(r,350,1040,"X SELECT    O BACK    TRIANGLE SEARCH    L1 R1 SWITCH TAB",1,125,141,161);
}
static void move_nav(int direction){Uint32 now=SDL_GetTicks();if(now-last_move<160)return;last_move=now;selected_nav=(selected_nav+direction+NAV_COUNT)%NAV_COUNT;}
static void handle_input(void){
 SDL_Event e;while(SDL_PollEvent(&e)){if(e.type==SDL_QUIT)running=0;if(e.type==SDL_KEYDOWN&&!e.key.repeat){switch(e.key.keysym.sym){case SDLK_ESCAPE:running=0;break;case SDLK_LEFT:case SDLK_UP:move_nav(-1);break;case SDLK_RIGHT:case SDLK_DOWN:move_nav(1);break;case SDLK_RETURN:case SDLK_SPACE:SDL_Log("Selected section: %s",nav_labels[selected_nav]);break;}}}
 if(controller){SDL_GameControllerUpdate();if(SDL_GameControllerGetButton(controller,SDL_CONTROLLER_BUTTON_DPAD_LEFT)||SDL_GameControllerGetButton(controller,SDL_CONTROLLER_BUTTON_DPAD_UP))move_nav(-1);if(SDL_GameControllerGetButton(controller,SDL_CONTROLLER_BUTTON_DPAD_RIGHT)||SDL_GameControllerGetButton(controller,SDL_CONTROLLER_BUTTON_DPAD_DOWN))move_nav(1);if(SDL_GameControllerGetButton(controller,SDL_CONTROLLER_BUTTON_B))running=0;}
}
int main(int argc,char **argv){
 (void)argc;(void)argv;
 if(SDL_Init(SDL_INIT_VIDEO|SDL_INIT_GAMECONTROLLER|SDL_INIT_EVENTS)!=0){SDL_Log("SDL_Init: %s",SDL_GetError());return 1;}
 SDL_SetHint(SDL_HINT_RENDER_DRIVER,"software");
 SDL_Window *window=SDL_CreateWindow("LunaPulse",SDL_WINDOWPOS_CENTERED,SDL_WINDOWPOS_CENTERED,SCREEN_W,SCREEN_H,SDL_WINDOW_FULLSCREEN);
 if(!window){SDL_Log("SDL_CreateWindow: %s",SDL_GetError());SDL_Quit();return 2;}
 SDL_Renderer *renderer=SDL_CreateRenderer(window,-1,SDL_RENDERER_ACCELERATED);
 if(!renderer)renderer=SDL_CreateRenderer(window,-1,SDL_RENDERER_SOFTWARE);
 if(!renderer){SDL_Log("SDL_CreateRenderer: %s",SDL_GetError());SDL_DestroyWindow(window);SDL_Quit();return 3;}
 SDL_RenderSetLogicalSize(renderer,SCREEN_W,SCREEN_H);
 for(int i=0;i<SDL_NumJoysticks();i++)if(SDL_IsGameController(i)){controller=SDL_GameControllerOpen(i);if(controller)break;}
 while(running){handle_input();draw_ui(renderer);SDL_RenderPresent(renderer);SDL_Delay(16);}
 if(controller)SDL_GameControllerClose(controller);
 SDL_DestroyRenderer(renderer);SDL_DestroyWindow(window);SDL_Quit();return 0;
}
