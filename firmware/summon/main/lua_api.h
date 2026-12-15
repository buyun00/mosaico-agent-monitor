#pragma once
#include <stdint.h>
#include <stdbool.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <math.h>
#include "cJSON.h"
#include "lua.h"
#include "lauxlib.h"
#include "lualib.h"
#define MAX_SCRIPT (192*1024)
#define MAX_ASSET (8*1024*1024)
#define PATH_LEN 80
#define FRAME_MAX 4096
#define W 480
#define H 480
static inline int limit(int x,int lo,int hi){ return x<lo ? lo : x>hi ? hi : x; }
static inline int arg(lua_State *L,int pos,int lo,int hi){
    lua_Integer v=luaL_checkinteger(L,pos);
    luaL_argcheck(L,v>=lo&&v<=hi,pos,"out of range"); return v;
}
static inline int val(lua_State *L,int i,int d,int lo,int hi){
    return lua_isnoneornil(L,i)?d:arg(L,i,lo,hi);
}
static inline void number(lua_State *L,const char *k,double n){lua_pushnumber(L,n); lua_setfield(L,-2,k);}
static inline void integer(lua_State *L,const char *k,lua_Integer n){lua_pushinteger(L,n);lua_setfield(L,-2,k);}
static inline void boolean(lua_State *L,const char *k,bool b){lua_pushboolean(L,b); lua_setfield(L,-2,k);}
static inline void str(lua_State *L,const char *k,const char *s){lua_pushstring(L,s); lua_setfield(L,-2,k);}
static inline int fail(lua_State *L,const char *err){lua_pushnil(L); lua_pushstring(L,err); return 2;}
#define MODULE(name,...) do{static const luaL_Reg reg[]={__VA_ARGS__,{NULL,NULL}}; luaL_newlib(L,reg);lua_setglobal(L,name);}while(0)
