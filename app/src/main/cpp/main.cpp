#include <android_native_app_glue.h>
#include <EGL/egl.h>
#include <GLES2/gl2.h>
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <ctime>

struct V { float x, z; };
static V operator+(V a, V b){ return {a.x+b.x, a.z+b.z}; }
static V operator-(V a, V b){ return {a.x-b.x, a.z-b.z}; }
static V operator*(V a, float s){ return {a.x*s, a.z*s}; }
static float len(V a){ return std::sqrt(a.x*a.x+a.z*a.z); }
static V norm(V a){ float l=len(a); return l>0.001f ? a*(1/l) : V{0,0}; }
static float clampf(float v,float a,float b){ return std::max(a,std::min(v,b)); }

struct Player { V p, home, dir; float cool; };
static Player pl[10];               // 0-4 blue (you), 5-9 red; 0 and 5 keepers
static V ball, vel; static float by, vy, timeLeft, pauseT;
static int score[2], active = 1, lastTouch = 0;
static V stick{0,0}; static int stickId=-1; static float sx, sy;
static bool wantShoot, wantPass, shootHeld, passHeld;

static void kickoff(){
    const V h[5]={{-28,0},{-16,-8},{-16,8},{-7,-4},{-2,3}};
    for(int i=0;i<5;i++){
        pl[i]={h[i],h[i],{1,0},0};
        V r={-h[i].x,-h[i].z}; pl[i+5]={r,r,{-1,0},0};
    }
    ball={0,0}; vel={0,0}; by=vy=0; pauseT=1.5f;
}
static void newMatch(){ score[0]=score[1]=0; timeLeft=180; kickoff(); }

static void kick(Player& p, V to, float power, float lift){
    vel=norm(to-ball)*power; vy=lift; p.cool=0.5f;
}
static void move(Player& p, V to, float speed, float dt){
    V d=to-p.p; if(len(d)<0.3f) return;
    p.dir=norm(d); p.p=p.p+p.dir*(speed*dt);
}

static void update(float dt){
    if(timeLeft<=0) return;
    if(pauseT>0){ pauseT-=dt; wantShoot=wantPass=false; return; }
    timeLeft-=dt;
    int near[2]={1,6};
    for(int t=0;t<2;t++) for(int i=t*5+1;i<t*5+5;i++)
        if(len(pl[i].p-ball)<len(pl[near[t]].p-ball)) near[t]=i;
    active=near[0];
    for(int i=0;i<10;i++){
        Player& p=pl[i]; int team=i/5; float goalX= team? -30.f:30.f;
        p.cool-=dt;
        if(i%5==0){
            move(p,{p.home.x, clampf(ball.z,-4.5f,4.5f)},7,dt);
        } else if(i==active){
            if(len(stick)>0.1f){ p.dir=norm(stick); p.p=p.p+stick*(11*dt); }
        } else if(i==near[1]){
            move(p,ball,8.5f,dt);
        } else {
            move(p,{clampf(p.home.x+ball.x*0.6f,-27,27), p.home.z+ball.z*0.3f},7,dt);
        }
        p.p.x=clampf(p.p.x,-30,30); p.p.z=clampf(p.p.z,-18,18);
        if(len(p.p-ball)<1.4f && by<2 && p.cool<=0){
            lastTouch=team;
            if(i%5==0) kick(p,{0,(float)(rand()%24-12)},26,7);
            else if(i==active && wantShoot) kick(p,{goalX,(float)(rand()%9-4)},33,5);
            else if(i==active && wantPass){
                int best=-1; float bs=-1e9f;
                for(int j=1;j<5;j++) if(j!=i){
                    float s=pl[j].p.x*0.5f-len(pl[j].p-p.p)*0.3f+10*(norm(pl[j].p-p.p).x*p.dir.x+norm(pl[j].p-p.p).z*p.dir.z);
                    if(s>bs){bs=s;best=j;}
                }
                kick(p,pl[best].p,22,1);
            }
            else if(team==1 && len(ball-V{goalX,0})<18) kick(p,{goalX,(float)(rand()%11-5)},27,4);
            else { vel=p.dir*(team? 10.f:12.5f); p.cool=0.12f; }
        }
    }
    wantShoot=wantPass=false;
    ball=ball+vel*dt; vel=vel*std::pow(0.45f,dt);
    vy-=20*dt; by+=vy*dt; if(by<0){ by=0; vy=-vy*0.55f; if(vy<1.5f) vy=0; }
    if(std::fabs(ball.z)>18){ ball.z=clampf(ball.z,-18,18); vel.z=-vel.z*0.7f; }
    if(std::fabs(ball.x)>30){
        if(std::fabs(ball.z)<5 && by<4){ score[ball.x>0?0:1]++; kickoff(); }
        else { ball.x=clampf(ball.x,-30,30); vel.x=-vel.x*0.7f; }
    }
}

// ---------- rendering ----------
static EGLDisplay dpy=EGL_NO_DISPLAY; static EGLSurface surf; static EGLContext ctx;
static int W,H; static GLint uM,uC; static float VP[16];

static void initGL(ANativeWindow* win){
    dpy=eglGetDisplay(EGL_DEFAULT_DISPLAY); eglInitialize(dpy,0,0);
    const EGLint att[]={EGL_RENDERABLE_TYPE,EGL_OPENGL_ES2_BIT,EGL_SURFACE_TYPE,EGL_WINDOW_BIT,
        EGL_RED_SIZE,8,EGL_GREEN_SIZE,8,EGL_BLUE_SIZE,8,EGL_DEPTH_SIZE,16,EGL_NONE};
    EGLConfig cfg; EGLint n; eglChooseConfig(dpy,att,&cfg,1,&n);
    surf=eglCreateWindowSurface(dpy,cfg,win,0);
    const EGLint ca[]={EGL_CONTEXT_CLIENT_VERSION,2,EGL_NONE};
    ctx=eglCreateContext(dpy,cfg,EGL_NO_CONTEXT,ca); eglMakeCurrent(dpy,surf,surf,ctx);
    const char* vs="attribute vec4 p;uniform mat4 m;void main(){gl_Position=m*p;}";
    const char* fs="precision mediump float;uniform vec4 c;void main(){gl_FragColor=c;}";
    GLuint pr=glCreateProgram();
    for(int i=0;i<2;i++){
        GLuint s=glCreateShader(i?GL_FRAGMENT_SHADER:GL_VERTEX_SHADER);
        glShaderSource(s,1,i?&fs:&vs,0); glCompileShader(s); glAttachShader(pr,s);
    }
    glBindAttribLocation(pr,0,"p"); glLinkProgram(pr); glUseProgram(pr);
    uM=glGetUniformLocation(pr,"m"); uC=glGetUniformLocation(pr,"c");
    glEnableVertexAttribArray(0);
    glEnable(GL_BLEND); glBlendFunc(GL_SRC_ALPHA,GL_ONE_MINUS_SRC_ALPHA);
}
static void termGL(){
    if(dpy==EGL_NO_DISPLAY) return;
    eglMakeCurrent(dpy,EGL_NO_SURFACE,EGL_NO_SURFACE,EGL_NO_CONTEXT);
    eglDestroyContext(dpy,ctx); eglDestroySurface(dpy,surf); eglTerminate(dpy); dpy=EGL_NO_DISPLAY;
}

static void camera(float tx){
    const float f=2.2f, n=1, fr=200, a=(float)W/H;
    const float ey=24, ez=36, l=std::sqrt(ey*ey+ez*ez), c=ez/l, s=ey/l;
    float P[16]={f/a,0,0,0, 0,f,0,0, 0,0,(fr+n)/(n-fr),-1, 0,0,2*fr*n/(n-fr),0};
    float Vw[16]={1,0,0,0, 0,c,s,0, 0,-s,c,0, -tx,-c*ey+s*ez,-s*ey-c*ez,1};
    for(int col=0;col<4;col++) for(int r=0;r<4;r++){
        VP[col*4+r]=0; for(int k=0;k<4;k++) VP[col*4+r]+=P[k*4+r]*Vw[col*4+k];
    }
}
// box centred at x,y,z with sizes w,h,d
static void box(float x,float y,float z,float w,float h,float d,float r,float g,float b){
    static const float q[6][12]={
        {-1,1,-1,-1,1,1,1,1,-1,1,1,1}, {-1,-1,1,1,-1,1,-1,1,1,1,1,1},
        {-1,-1,-1,-1,1,-1,1,-1,-1,1,1,-1}, {-1,-1,-1,-1,-1,1,-1,1,-1,-1,1,1},
        {1,-1,-1,1,1,-1,1,-1,1,1,1,1}, {-1,-1,-1,1,-1,-1,-1,-1,1,1,-1,1}};
    static const float light[6]={1.0f,0.85f,0.55f,0.7f,0.7f,0.4f};
    float m[16];
    for(int i=0;i<4;i++){
        m[i]=VP[i]*w/2; m[4+i]=VP[4+i]*h/2; m[8+i]=VP[8+i]*d/2;
        m[12+i]=VP[i]*x+VP[4+i]*y+VP[8+i]*z+VP[12+i];
    }
    glUniformMatrix4fv(uM,1,GL_FALSE,m);
    for(int i=0;i<6;i++){
        glUniform4f(uC,r*light[i],g*light[i],b*light[i],1);
        glVertexAttribPointer(0,3,GL_FLOAT,GL_FALSE,0,q[i]); glDrawArrays(GL_TRIANGLE_STRIP,0,4);
    }
}
// 2D rectangle in pixels, origin top-left
static void rect(float x,float y,float w,float h,float r,float g,float b,float a){
    static const float q[]={0,0,1,0,0,1,1,1};
    float m[16]={2*w/W,0,0,0, 0,-2*h/H,0,0, 0,0,1,0, 2*x/W-1,1-2*y/H,0,1};
    glUniformMatrix4fv(uM,1,GL_FALSE,m); glUniform4f(uC,r,g,b,a);
    glVertexAttribPointer(0,2,GL_FLOAT,GL_FALSE,0,q); glDrawArrays(GL_TRIANGLE_STRIP,0,4);
}
static void digit(int n,float x,float y,float s){   // seven-segment
    static const int seg[10]={63,6,91,79,102,109,125,7,127,111};
    const float t=s*0.2f;
    const float R[7][4]={{0,0,s,t},{s-t,0,t,s},{s-t,s,t,s},{0,2*s-t,s,t},{0,s,t,s},{0,0,t,s},{0,s-t/2,s,t}};
    for(int i=0;i<7;i++) if(seg[n]>>i&1) rect(x+R[i][0],y+R[i][1],R[i][2],R[i][3],1,1,1,1);
}
static void number(int v,float x,float y,float s){ digit(v/10%10,x,y,s); digit(v%10,x+s*1.4f,y,s); }

static void draw(){
    eglQuerySurface(dpy,surf,EGL_WIDTH,&W); eglQuerySurface(dpy,surf,EGL_HEIGHT,&H);
    glViewport(0,0,W,H); glClearColor(0.45f,0.7f,0.95f,1);
    glClear(GL_COLOR_BUFFER_BIT|GL_DEPTH_BUFFER_BIT); glEnable(GL_DEPTH_TEST);
    camera(clampf(ball.x*0.8f,-20,20));
    for(int i=0;i<12;i++) box(-27.5f+i*5,-0.5f,0,5,1,40, 0.1f,i%2?0.55f:0.65f,0.15f);
    for(float z: {-18.f,18.f}) box(0,0.02f,z,60,0.05f,0.25f,1,1,1);
    for(float x: {-30.f,0.f,30.f}) box(x,0.02f,0,0.25f,0.05f,36,1,1,1);
    for(int i=0;i<32;i++){ float a=i*0.19635f; box(6*std::cos(a),0.03f,6*std::sin(a),0.4f,0.05f,0.4f,1,1,1); }
    for(float x: {-30.f,30.f}){
        box(x,2,-5,0.3f,4,0.3f,1,1,1); box(x,2,5,0.3f,4,0.3f,1,1,1); box(x,4,0,0.3f,0.3f,10.3f,1,1,1);
    }
    for(int i=0;i<3;i++) box(0,1+i*1.5f,-23-i*2.f,66,1.5f,2, 0.5f+i*0.1f,0.5f,0.6f);
    for(int i=0;i<10;i++){
        V p=pl[i].p; bool red=i>=5, keep=i%5==0;
        float r=keep?0.95f:(red?0.9f:0.1f), g=keep?(red?0.5f:0.9f):0.15f, b=keep?0.05f:(red?0.1f:0.95f);
        float swing=std::sin((p.x+p.z)*3)*0.35f;
        box(p.x-0.25f,0.45f,p.z+swing,0.35f,0.9f,0.35f,0.1f,0.1f,0.1f);
        box(p.x+0.25f,0.45f,p.z-swing,0.35f,0.9f,0.35f,0.1f,0.1f,0.1f);
        box(p.x,1.5f,p.z,1,1.2f,0.6f,r,g,b);
        box(p.x,2.45f,p.z,0.6f,0.6f,0.6f,0.55f,0.35f,0.22f);
        if(i==active) box(p.x,3.5f,p.z,0.5f,0.5f,0.5f,1,1,0);
    }
    box(ball.x,0.05f,ball.z,0.8f,0.02f,0.8f,0.05f,0.25f,0.05f);
    box(ball.x,0.4f+by,ball.z,0.7f,0.7f,0.7f,1,1,1);

    glDisable(GL_DEPTH_TEST);
    float u=H/20.f;
    rect(W/2-6*u,u*0.4f,12*u,2.8f*u,0,0,0,0.6f);
    rect(W/2-6*u,u*0.4f,0.4f*u,2.8f*u,0.1f,0.2f,1,1); rect(W/2+5.6f*u,u*0.4f,0.4f*u,2.8f*u,1,0.15f,0.1f,1);
    number(score[0],W/2-5*u,u*0.8f,u); number(score[1],W/2+2.6f*u,u*0.8f,u);
    number((int)std::ceil(std::max(timeLeft,0.f)/1),W/2-0.9f*u,u*1.2f,u*0.65f);
    float cx=stickId>=0?sx:3.5f*u, cy=stickId>=0?sy:H-4*u;
    rect(cx-2.5f*u,cy-2.5f*u,5*u,5*u,1,1,1,0.2f);
    rect(cx+stick.x*2*u-u,cy+stick.z*2*u-u,2*u,2*u,1,1,1,0.6f);
    rect(W-5*u,H-6*u,4*u,4*u,1,0.3f,0.1f,0.7f);      // SHOOT (orange)
    rect(W-10*u,H-4.5f*u,3.5f*u,3.5f*u,0.1f,0.5f,1,0.7f); // PASS (blue)
    if(timeLeft<=0) rect(W/2-4*u,H/2-u,8*u,2*u,1,0.85f,0,0.9f); // full time: tap
    eglSwapBuffers(dpy,surf);
}

static int32_t input(android_app*, AInputEvent* e){
    if(AInputEvent_getType(e)!=AINPUT_EVENT_TYPE_MOTION) return 0;
    int a=AMotionEvent_getAction(e), act=a&AMOTION_EVENT_ACTION_MASK;
    int idx=a>>AMOTION_EVENT_ACTION_POINTER_INDEX_SHIFT;
    bool down=act==AMOTION_EVENT_ACTION_DOWN||act==AMOTION_EVENT_ACTION_POINTER_DOWN;
    bool up=act==AMOTION_EVENT_ACTION_UP||act==AMOTION_EVENT_ACTION_POINTER_UP||act==AMOTION_EVENT_ACTION_CANCEL;
    float u=H/20.f;
    if(down && timeLeft<=0){ newMatch(); return 1; }
    for(int i=0;i<(int)AMotionEvent_getPointerCount(e);i++){
        int id=AMotionEvent_getPointerId(e,i);
        float x=AMotionEvent_getX(e,i), y=AMotionEvent_getY(e,i);
        if(down && i==idx){
            if(x<W/2){ stickId=id; sx=x; sy=y; }
            else if(x>W-6*u) wantShoot=true; else wantPass=true;
        }
        if(id==stickId){
            V d={(x-sx)/(2*u),(y-sy)/(2*u)}; stick=len(d)>1?norm(d):d;
            if((up&&i==idx)||act==AMOTION_EVENT_ACTION_CANCEL){ stickId=-1; stick={0,0}; }
        }
    }
    return 1;
}
static void command(android_app* app,int32_t c){
    if(c==APP_CMD_INIT_WINDOW && app->window) initGL(app->window);
    if(c==APP_CMD_TERM_WINDOW) termGL();
    if(c==APP_CMD_LOST_FOCUS){ stickId=-1; stick={0,0}; }
}
static double now(){ timespec t; clock_gettime(CLOCK_MONOTONIC,&t); return t.tv_sec+t.tv_nsec*1e-9; }

void android_main(android_app* app){
    app->onAppCmd=command; app->onInputEvent=input;
    newMatch(); double last=now();
    while(true){
        int events; android_poll_source* src;
        while(ALooper_pollOnce(dpy!=EGL_NO_DISPLAY?0:-1,nullptr,&events,(void**)&src)>=0){
            if(src) src->process(app,src);
            if(app->destroyRequested){ termGL(); return; }
        }
        double t=now(); float dt=std::min((float)(t-last),0.05f); last=t;
        if(dpy!=EGL_NO_DISPLAY){ update(dt); draw(); }
    }
}
