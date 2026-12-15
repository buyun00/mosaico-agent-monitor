-- Simulated device inputs only. The app, JSON decoder, font, pixels and drawing code are shared.
local load_app,cfg=...
local state={ms=0,frames=0,left=cfg.left or "camera",right=cfg.right or "interact",power=true}
local report=""
local queued=cfg.payload
local accel={x=cfg.tilt or 0,y=0,z=1,gx=0,gy=0,gz=0}
local pressed,point={},nil
local function ok() return true end
local function absent() return nil,"unavailable in simulator" end
local function copy(t)
  local a={}
  for k,v in pairs(t) do a[k]=v end
  return a
end
local brightness=screen.brightness
board={
  info=function()
    return {ms=state.ms,frames=state.frames,board="V1.2",brightness=brightness(),
      imu=true,touch=true,motor=true,mag0=true,mag1=true,display=true,gauge=true,nand=true,
      pending=false,left=state.left,right=state.right}
  end,
  battery=function() return {state_of_charge=cfg.charge or 78,voltage_mv=4038,current_ma=16,temperature_c=27} end,
  buttons=function() return copy(pressed) end,
  touch=function() return point and {copy(point)} or {} end,
  sleep=absent,poweroff=absent,led=absent
}
imu={read=function()return copy(accel) end,mag=absent}
haptic={buzz=ok}
audio={tone=ok,play=absent,level=ok,read=absent,close=ok}
usb={recv=function() local data=queued queued=nil return data end,
     send=ok,status=function(value) report=value end}
local slots={}
slot={info=function(s)return {kind=state[s],owner=slots[s] and 1 or 0} end,
  rescan=ok,close=function(s) slots[s]=nil return true end}
interact={open=function(s,mode)
    if state[s]~="interact" then return absent() end
    slots[s]=true return mode=="key" and "key" or "touch"
  end,
  read=function(s)
    if not slots[s] then return absent() end
    return {light=cfg.light or 62,raw=2300,motion=cfg.motion or false,warm=true,
            left=pressed.left,right=pressed.right}
  end,led=ok,ir=absent,close=slot.close}
joystick={open=function(s)slots[s]=state[s]=="joystick" return slots[s] end,
  read=function()return {x=0,y=0,ready=true,keys={false,false,false,false,false}} end,
  calibrate=ok,close=slot.close}
camera={open=absent,close=ok,preview=absent,read=absent,capture=absent,flash=absent,
  info=absent,stream=absent,restart=absent,sleep=absent,exposure=absent,discard=absent}
local files={}
fs={read=function(key,off,n)
    local s=files[key] if not s then return nil,"missing" end
    return s:sub(1+(off or 0),(off or 0)+(n or 262144))
  end,write=function(k,v)files[k]=v return true end,remove=function(k)files[k]=nil return true end,
  list=function()local a={} for k in pairs(files) do a[#a+1]=k end return a end,
  info=function()return {type="sim",total=0,used=0} end}
local app=load_app()
assert(type(app)=="table" and type(app.frame)=="function","expected frame(t,dt)")
local nextEvent=1
return function(t,dt)
  state.frames=state.frames+1
  state.ms=t
  while cfg.events[nextEvent] and cfg.events[nextEvent].at<=t do
    local e=cfg.events[nextEvent]
    if e.buttons then pressed=e.buttons end
    if e.point then point=e.point elseif e.release then point=nil end
    if e.ax then accel.x=e.ax end
    if e.ay then accel.y=e.ay end
    if e.az then accel.z=e.az end
    if e.payload then queued=e.payload end
    nextEvent=nextEvent+1
  end
  local delay=app.frame(t,dt)
  return delay,report
end
