void push_json(lua_State *L,const cJSON *v,int depth)
{
    if(!v||depth>10){lua_pushnil(L);return;}
    if(cJSON_IsString(v))lua_pushstring(L,v->valuestring);
    else if(cJSON_IsBool(v))lua_pushboolean(L,cJSON_IsTrue(v));
    else if(cJSON_IsNumber(v)){
        if(v->valuedouble==v->valueint)lua_pushinteger(L,v->valueint);
        else lua_pushnumber(L,v->valuedouble);
    }
    else if(cJSON_IsArray(v)||cJSON_IsObject(v)){
        luaL_checkstack(L,4,"JSON depth");lua_newtable(L);int i=0;
        for(const cJSON *c=v->child;c;c=c->next){
            push_json(L,c,depth+1);
            if(c->string)lua_setfield(L,-2,c->string);else lua_rawseti(L,-2,++i);
        }
    }else lua_pushnil(L);
}
static int json_body(lua_State *L){push_json(L,lua_touserdata(L,1),0);return 1;}
static int json_decode(lua_State *L){
    size_t n;const char *s=luaL_checklstring(L,1,&n);
    if(n>FRAME_MAX)return fail(L,"JSON too long");
    // Bound nesting before calling cJSON on a microcontroller stack.
    int depth=0;bool quoted=false;
    for(size_t i=0;i<n;i++){
        if(quoted&&s[i]=='\\'){i++;continue;}
        if(s[i]=='"')quoted=!quoted;
        if(!quoted&&(s[i]=='{'||s[i]=='[')&&++depth>10)return fail(L,"JSON depth");
        if(!quoted&&(s[i]=='}'||s[i]==']'))depth--;
    }
    cJSON *v=cJSON_ParseWithLengthOpts(s,n+1,NULL,true);
    if(!v)return fail(L,"invalid JSON");
    lua_pushcfunction(L,json_body);lua_pushlightuserdata(L,v);
    int rc=lua_pcall(L,1,1,0);cJSON_Delete(v);
    if(rc!=LUA_OK)return lua_error(L);
    return 1;
}
static void open_runtime(lua_State *L){
    const luaL_Reg libs[]={{"_G",luaopen_base},{"table",luaopen_table},{"string",luaopen_string},
        {"math",luaopen_math},{"utf8",luaopen_utf8},{NULL,NULL}};
    for(const luaL_Reg *p=libs;p->name;p++){luaL_requiref(L,p->name,p->func,1);lua_pop(L,1);}
    const char *deny[]={"collectgarbage","load","loadfile","dofile","pcall","xpcall","setmetatable","print",NULL};
    for(int i=0;deny[i];i++){lua_pushnil(L);lua_setglobal(L,deny[i]);}
    MODULE("json",{"decode",json_decode});
}
