-- Summon Bot / Mosaico • all coordinates are in native 480 × 480 panel pixels.
local S,cos,sin,min,max,floor=screen,math.cos,math.sin,math.min,math.max,math.floor
local BG,FG,SOFT,MUTED,TEAL,AMBER,RED=0x060B11,0xF6F8F4,0xACC2D2,0x748CA2,0x77E7C2,0xF6CA78,0xFF876E
local inks={0x67DCC5,0x85AAF6,0xCA9AFF,0xF1BD77,0xE28095}
local faces={0x597C91,0x648468,0x867399,0x7D824B,0xAF7286,0xBC8053}
local now,down,prevA,prevB=0,nil,false,false
local page,accent,tankPage,tankIndex=1,1,0,1
local d,stamp,blinkUntil,swirlUntil,burstUntil,shakeAt,noticeUntil={},-30000,0,0,0,-3000,0
local battery,nextBattery,mods,nextModule,info=nil,0,{},0,board.info()
local online,muted,tilt,v,flat,dark=false,false,0,0,nil,false
local ax,ay,az=0,0,1
local lx,ly,filterX,filterY=0,0,0,0
local focusEnd,remaining,finished=nil,25*60,false
local cameraOn,cameraNote,photoAt,lightMode=false,nil,0,false
local msg,deadline="",0
local photos,photoIndex,viewer={},0,nil
local previousBrightness,nextTank=56,10000
local function nameOfPhoto(i)
  return i==1 and "photo.jpg" or string.format("photo-%03d.jpg",i)
end
local function loadPhotos()
  local found={}
  for _,name in ipairs(fs.list() or {}) do
    local i=name=="photo.jpg" and 1 or tonumber(name:match("^photo%-(%d+)%.jpg$"))
    if i and i>0 and i<1000000 and name==nameOfPhoto(i) then found[#found+1]=i end
  end
  table.sort(found)
  photos=found photoIndex=#photos
end
local function text(x,y,s,c,z,align)
  S.text(x,y,tostring(s),c or FG,z or 22,align or 'left')
end
local function mid(y,s,c,z) text(240,y,s,c,z,'center') end
local function fit(s,w,z)
  if not s then return "" end
  if S.width(s,z)<=w then return s end
  local n=utf8.len(s)
  if not n then return "" end
  while n>1 do
    local cut=s:sub(1,utf8.offset(s,n)-1)..'…'
    if S.width(cut,z)<=w then return cut end
    n=n-1
  end
  return "…"
end
local function feedback(duration,strength)
  if not (down and down.virtual) and not muted and not dark then haptic.buzz(duration or 26,strength or 65) end
end
local function toast(s) msg=s deadline=now+1450 end
local function closeCam()
  if cameraOn then camera.close() end
  cameraOn=false cameraNote=nil viewer=nil photoAt=0
end
local function showPhoto(index)
  if #photos==0 then toast("还没有照片") return end
  local i=(index-1)%#photos+1
  local bytes,w,h=S.jpeg(nameOfPhoto(photos[i]),380)
  if not bytes then toast("读取失败") return end
  if not viewer then camera.stream(false) end
  photoIndex=i viewer={image=bytes,w=w,h=h}
end
local function savePhoto()
  local i=(photos[#photos] or 0)+1
  local bound=i+20
  while i<bound and fs.read(nameOfPhoto(i),0,1) do i=i+1 end
  if i>=bound or i>=1000000 then toast("相册已满") return end
  local name=nameOfPhoto(i)
  local n,err=camera.capture(name,85)
  if n then
    photos[#photos+1]=i photoIndex=#photos photoAt=now+2000 feedback(48)
  else toast(err or "保存失败") end
end
local function setPage(p)
  closeCam()
  page=(p-1)%4+1 feedback()
  if page==2 then tankPage=0 end
end
local function live()
  return d.online and now-stamp<10500
end
local function update()
  for _=1,6 do
    local raw=usb.recv()
    if not raw then break end
    local n=json.decode(raw)
    if type(n)=='table' and n.kind=='summon' then
      if n.online and online then
        if d.running and not n.running then burstUntil=now+2400 feedback(60,72) end
        if (n.ideas or 0)>(d.ideas or 0) then noticeUntil=now+4800 feedback(30,70) end
        if n.bots and d.bots and n.bots>d.bots then burstUntil=now+2800 feedback(80) end
        for i,q in ipairs(n.tanks or {}) do
          local old=(d.tanks or {})[i]
          if q.percent and q.percent<=15 and not q.stale and old and old.name==q.name and (old.percent or 0)>15 then
            feedback(95,58) toast(q.name..'  '..q.percent..'%')
          end
        end
      end
      d=n stamp=now
    end
  end
  online=live()
  if now>=nextTank then tankIndex=tankIndex+1 nextTank=now+10000 end
  if now>=nextBattery then battery=board.battery() nextBattery=now+(battery and 30000 or 1500) end
end
local function drawHeader(title)
  S.circle(35,42,5,online and TEAL or AMBER)
  text(51,27,title or "Summon Bot",FG,23)
  if muted then text(245,31,"Zz",AMBER,17) end
  text(397,28,now-stamp<10500 and d.time or "--:--",SOFT,21,'right')
  S.rect(411,35,33,16,MUTED,5)
  S.rect(413,37,29,12,BG,3)
  S.rect(445,40,3,6,MUTED,1)
  if battery and battery.state_of_charge<=100 then
    local b=battery.state_of_charge
    S.rect(415,39,b*.25,8,b<=15 and RED or TEAL,2)
  else S.line(420,43,435,43,MUTED,2) end
end
local function footer()
  if deadline>now then
    S.rect(58,425,364,40,0x172735,20)
    mid(431,fit(msg,338,20),TEAL,20)
  else
    for i=1,4 do
      local x=240+(i-2.5)*26
      if page==i then S.rect(x-10,445,20,6,TEAL,3) else S.circle(x,448,3,0x394F60) end
    end
  end
end
local function value(q)
  if not q then return "--" end
  return q.percent and (floor(q.percent+.5).."%") or q.balance or "--"
end
local function tint(q,i)
  if q.stale then return MUTED end
  if q.percent and q.percent<=15 then return RED end
  return inks[(i-1)%#inks+1]
end
local function home()
  drawHeader()
  local jobs=online and (d.jobs or 0) or 0
  local active=online and d.running
  local pose=not online and "sleep" or active and "work" or "idle"
  if now<noticeUntil then pose="notify" end
  if now<burstUntil then pose="burst" end
  if now<blinkUntil then pose="wink" end
  if now<swirlUntil then pose="swirl" end
  local y=196
  for i=1,5 do
    local a=i*1.2566+now*.00018
    S.circle(240+159*cos(a),y+106*sin(a),i%2+1,0x234556)
  end
  S.avatar(240,y,98,faces[accent],pose,now,filterX,filterY,min(12,jobs))
  local label=not online and ("等待连接电脑") or active and
    (jobs>0 and (jobs.." 路任务进行中") or "工作中") or now<burstUntil and "任务完成" or "休息中"
  if now<noticeUntil then label="有新提案" end
  mid(315,label,FG,28)
  local qlist=online and d.tanks or {}
  local q=qlist[(tankIndex-1)%max(1,#qlist)+1]
  local line=online and (active and d.group and #d.group>0 and d.group or "轻触互动   ·   左滑查看额度") or "USB  /  Summon Link"
  mid(359,fit(line,420,19),SOFT,19)
  if q then
    local index=(tankIndex-1)%#qlist+1
    mid(395,q.name.."   "..value(q)..(q.stale and "  ·  旧" or ""),tint(q,index),20)
  elseif online then mid(395,"额度暂无数据",MUTED,19) end
end
local function tanks()
  drawHeader("剩余额度")
  local list=online and d.tanks or {}
  local count=#list
  if count==0 then mid(211,online and '暂无额度数据' or '等待连接电脑',SOFT,25) return end
  local pages=math.ceil(count/3)
  tankPage=tankPage%pages
  local start=tankPage*3
  local n=min(3,count-start)
  local w=n==1 and 226 or n==2 and 180 or 130
  local x0=(480-n*w-(n-1)*14)/2
  for k=1,n do
    local i=start+k
    local q=list[i]
    local x=x0+(w+14)*(k-1)
    local c=tint(q,i)
    text(x+w/2,88,fit(q.name,w,20),SOFT,20,'center')
    if q.percent then
      S.tank(x,128,w,194,q.percent,tilt,now+570*i,c)
      text(x+w/2,338,value(q),c,27,'center')
    else
      S.rect(x,128,w,194,0x1E3349,18,0x122132)
      S.rect(x+2,130,w-4,190,0x102033,16,0x0B1522)
      local cx=x+w/2
      if q.balance then
        S.rect(cx-19,171,38,27,c,6)
        S.rect(cx-17,173,34,23,0x112135,5)
        S.rect(cx+3,179,18,12,c,4)
        S.circle(cx+9,185,2,0x112135)
      end
      local amount=value(q)
      local sz=26
      while sz>12 and S.width(amount,sz)>w-10 do sz=sz-1 end
      text(cx,222,fit(amount,w-10,sz),c,sz,'center')
      text(cx,342,q.balance and "余额" or "暂无数据",SOFT,20,'center')
    end
    if q.active then S.circle(x+w/2,123,3,TEAL) end
    if q.stale then text(x+w/2,376,"已过期",MUTED,15,'center') end
  end
  mid(399,pages>1 and ("轻点翻页    "..(tankPage+1).." / "..pages) or "倾斜屏幕   ·   摇一摇刷新",MUTED,17)
end
local function compact(n)
  if not n then return "--" end
  if n>=1000000 then return string.format("%.2f M",n/1000000) end
  if n>=1000 then return string.format("%.1f K",n/1000) end
  return tostring(floor(n))
end
local function stats()
  drawHeader("今日用量")
  S.rect(27,85,426,145,0x192B3A,26,0x0C1723)
  text(50,107,"Token",SOFT,19) text(50,144,compact(online and d.tokens),FG,36)
  text(430,107,"缓存命中率",SOFT,19,'right')
  text(430,144,online and d.cache and string.format("%.1f%%",d.cache) or "--",TEAL,30,'right')
  local cost=online and d.low and string.format("$%.3f",d.low) or "--"
  if online and d.high and d.high~=d.low then cost=cost..string.format(" – $%.3f",d.high) end
  text(50,197,"参考费用   "..cost,MUTED,17)
  text(38,265,"专注计时",SOFT,21)
  text(36,302,string.format("%02d:%02d",floor(remaining/60),remaining%60),FG,43)
  S.rect(301,292,137,63,focusEnd and 0x512C25 or 0x194438,22)
  text(369,310,focusEnd and "暂停" or finished and "重置" or "开始",focusEnd and RED or TEAL,22,'center')
  S.rect(38,384,400,6,0x192D3D,3)
  S.rect(38,384,400*(1-remaining/1500),6,TEAL,3)
  mid(403,"轻点右侧按钮   ·   长按重置",MUTED,16)
end
local function readModules()
  if now<nextModule then return end
  nextModule=now+800
  info=board.info()
  for _,side in ipairs({'left','right'}) do
    local kind=info[side]
    if side=="left" and cameraOn and kind=="empty" then closeCam() end
    if not mods[side] or mods[side].kind~=kind or
      ((kind=="interact" or kind=="joystick") and not mods[side].mode) then
      local m={kind=kind} mods[side]=m
      if kind=="interact" then m.mode=interact.open(side,"auto",45)
      elseif kind=="joystick" then m.mode=joystick.open(side) end
    end
  end
end
local function handleKeys()
  local b=board.buttons()
  if b.ai and not prevA then
    if cameraOn then closeCam() else setPage(page+1) end
  end
  if b.boot and not prevB then muted=not muted toast(muted and "已静音" or "已开启反馈") end
  prevA=b.ai prevB=b.boot
  for side,m in pairs(mods) do
    local e
    if m.mode and m.kind=="interact" then
      e=interact.read(side)
      if e then
        if e.left and not m.a then setPage(page-1) end
        if e.right and not m.b then setPage(page+1) end
        m.a=e.left m.b=e.right m.state=e
        local led=(lightMode and not muted and not dark) and (online and (d.running and 0x48AFF1 or 0x38CF98) or 0xCF7B28) or 0
        if led~=m.led then interact.led(side,led) m.led=led end
      end
    elseif m.mode and m.kind=="joystick" then
      e=joystick.read(side)
      if e then
        if e.ready and math.abs(e.x)>.7 and not m.a then setPage(page+(e.x>0 and 1 or -1)) end
        m.a=math.abs(e.x)>.5 m.state=e
        if e.keys[1] and not m.b then blinkUntil=now+700 feedback() end
        m.b=e.keys[1]
      end
    end
  end
end
local function modules()
  if cameraOn then
    if viewer then
      S.rgb565((480-viewer.w)/2,(396-viewer.h)/2,viewer.w,viewer.h,viewer.image)
    else
      local ok=camera.preview(380,50,8)
      cameraNote=not ok and "相机未就绪" or nil
      if cameraNote then mid(200,cameraNote,AMBER,22) end
    end
    if deadline>now or viewer or photoAt>now then
      S.rect(80,336,320,42,0x101C29,15)
      local label=deadline>now and msg or viewer and (nameOfPhoto(photos[photoIndex]).."   "..photoIndex.."/"..#photos)
                  or ("已保存  "..nameOfPhoto(photos[#photos]))
      mid(345,fit(label,295,18),FG,18)
    end
    for i,v in ipairs(viewer and {"上一张","预览","下一张"} or {"返回","相册","拍照"}) do
      local x=82+(i-1)*158
      S.rect(x-66,403,132,56,i==3 and 0x164337 or 0x253443,18)
      text(x,418,v,i==3 and TEAL or FG,21,'center')
    end
    return
  end
  drawHeader("硬件")
  local function tile(i,side,title)
    local m=mods[side] or {}
    local k=m.kind or 'unknown'
    local t=m.state
    local name=({camera="摄像头",interact="交互板",joystick="摇杆",empty="未插入",unknown="识别中"})[k] or k
    local y=81+(i-1)*114
    S.rect(25,y,430,103,0x162534,21,0x101C29)
    text(47,y+15,title.."   "..name,FG,23)
    local hint=k=="camera" and "轻点预览" or k=="interact" and "轻点切换灯光" or "—"
    if k=="interact" and t then hint="光照 "..t.light.."%   "..(t.warm and (t.motion and "有人" or "无人") or "预热中") end
    if k=="joystick" and t then hint=t.ready and string.format("X %+.2f    Y %+.2f",t.x,t.y) or "校准中" end
    text(47,y+58,hint,SOFT,18)
    if k=="camera" then text(423,y+35,">",TEAL,26,'right') end
    if k=="interact" then text(428,y+36,lightMode and "关灯" or "开灯",TEAL,18,'right') end
  end
  tile(1,'left','左') tile(2,'right','右')
  text(33,328,"亮度",SOFT,20)
  S.rect(108,337,244,8,0x26394A,4) S.rect(108,337,244*info.brightness/100,8,TEAL,4)
  text(440,328,info.brightness.."%",FG,20,'right')
  mid(388,(info.nand and 'NAND' or 'NOR').."   ·   "..(muted and "静音" or "反馈开启").."   ·   "..(battery and string.format("%.0f mV",battery.voltage_mv) or "--"),MUTED,17)
end
local function tap(x,y,held)
  if cameraOn then
    if y>=390 then
      if viewer then
        if x>=160 and x<320 then
          viewer=nil photoAt=0
          if not camera.stream(true) then closeCam() toast("相机未就绪") end
        else showPhoto(photoIndex+(x<160 and -1 or 1)) end
      elseif x<160 then closeCam()
      elseif x<320 then showPhoto(#photos)
      else savePhoto() end
    end
    return
  end
  if y<70 then muted=not muted toast(muted and '已静音' or '反馈开启') return end
  if page==1 then
    if y>370 then setPage(2) return end
    blinkUntil=now+630 feedback(35,62)
    if held>600 then accent=accent%#faces+1 burstUntil=now+1000 end
  elseif page==2 then tankPage=tankPage+1 feedback()
  elseif page==3 and y>250 then
    if held>650 or finished then remaining=1500 focusEnd=nil finished=false
    elseif x>250 then
      if focusEnd then focusEnd=nil else focusEnd=now+remaining*1000 end
    end
    feedback()
  elseif page==4 then
    if y>=310 and y<=375 then
      local v=max(8,min(100,floor((x-108)/2.44+.5)))
      S.brightness(v) info.brightness=v
    elseif y<=298 then
      local m=mods[y<190 and 'left' or 'right']
      if m and m.kind=='camera' then
        local ok,err=camera.open()
        cameraOn=not not ok
        if ok then loadPhotos() else toast(err or "相机未就绪") end
      elseif m and m.kind=='interact' then lightMode=not lightMode feedback()
      elseif m and m.kind=='joystick' then joystick.calibrate(y<190 and 'left' or 'right') end
    elseif y>380 then muted=not muted end
  end
end
local function touch()
  local p=(board.touch(true) or {})[1]
  if p then
    if down and down.virtual and not p.virtual then down=nil end
    if not down then down={t=now,x=p.x,y=p.y,virtual=p.virtual} end
    down.lastX=p.x down.lastY=p.y
    if page==4 and not cameraOn and not down.virtual and down.y>=310 and down.y<=375 then
      local value=max(8,min(100,floor((p.x-108)/2.44+.5)))
      if value~=info.brightness then S.brightness(value) info.brightness=value end
      down.slider=true
    end
    lx=(p.x-240)*.152 ly=(p.y-196)*.145
  elseif down then
    local dx=down.lastX-down.x local dy=down.lastY-down.y
    if down.slider then feedback(10,27)
    elseif math.abs(dx)>68 and math.abs(dx)>math.abs(dy) then
      if viewer then showPhoto(photoIndex+(dx<0 and 1 or -1))
      else setPage(page+(dx<0 and 1 or -1)) end
    elseif math.abs(dx)<36 and math.abs(dy)<38 then
      -- Simulated taps can inspect display states but never open the camera, toggle outputs or start a timer.
      if not down.virtual or (not cameraOn and down.y>=70 and page<=2) then tap(down.x,down.y,now-down.t) end
    end
    down=nil
  else
    lx=10*sin(now*.0011)+ax*12 ly=4*cos(now*.0013)+ay*6
  end
  filterX=filterX+(lx-filterX)*.34 filterY=filterY+(ly-filterY)*.34
end
local function motion(dt)
  local s=imu.read()
  if not s then return end
  ax,ay,az=s.x,s.y,s.z
  local f=min(.055,dt*.001)
  v=v+((-ax*.73-tilt)*49-v*7)*f
  tilt=tilt+v*f
  if ax*ax+ay*ay+az*az>3.1 and now-shakeAt>2200 then
    shakeAt=now swirlUntil=now+1450 tankIndex=tankIndex+1 usb.send('refresh') feedback(40)
  end
  if az<-.87 and math.abs(ay)<.36 and math.abs(ax)<.36 then
    flat=flat or now
    if not dark and now-flat>1600 then previousBrightness=info.brightness or 56 dark=true closeCam() down=nil S.brightness(5) end
  else
    flat=nil
    if dark then dark=false S.brightness(previousBrightness) blinkUntil=now+500 end
  end
end
local pages={home,tanks,stats,modules}
local nextReport,reportedPage,reportedGroup=0,0,-1
return {name="Summon Bot",frame=function(t,dt)
  now=t
  update() motion(dt) readModules() handleKeys()
  if focusEnd then
    remaining=max(0,math.ceil((focusEnd-now)/1000))
    if remaining==0 then
      finished=true focusEnd=nil burstUntil=now+2300
      feedback(220,65) if not muted and not dark then audio.tone(740,105) audio.close() end
      toast("专注完成")
    end
  end
  S.clear(BG)
  if not dark then
    touch() pages[page]()
    if not cameraOn then footer() end
  end
  local group=page==2 and tankPage+1 or 0
  if usb.status and (now>=nextReport or page~=reportedPage or group~=reportedGroup) then
    local right=mods.right or {}
    usb.status(string.format("page=%d online=%d tanks=%d usage=%d battery=%d right=%s input=%d camera=%d dim=%d group=%d",
      page,online and 1 or 0,#(d.tanks or {}),d.tokens and 1 or 0,battery and 1 or 0,
      tostring(right.mode or "-"),right.state and 1 or 0,cameraOn and 1 or 0,dark and 1 or 0,group))
    reportedPage=page reportedGroup=group nextReport=now+1000
  end
  if dark then return 180 end
  return (page==1 or page==2 or cameraOn) and 33 or 55
end}
