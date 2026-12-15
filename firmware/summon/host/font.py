"""Pack the existing Mosaico monitor glyphs into a small ROM font and an optional full USB asset."""
import struct, pathlib, re, zlib, sys
project = pathlib.Path(__file__).resolve().parents[1]
source = pathlib.Path(sys.argv[1]) if len(sys.argv)>1 else project.parent/'presence-monitor/main/dashboard_font.h'
if len(sys.argv)==1 and not source.exists():
    source=project.parent/'main/dashboard_font.h'
src = source.read_text(encoding='utf-8')
a,b = src.split('glyph_compressed[]={')
index = [tuple(map(int,g)) for g in re.findall(r'\{(\d+),(\d+),(\d+),(\d+)\}',a)]
raw = zlib.decompress(bytes(map(int,re.findall(r'\d+',b))))
def pack(allowed):
    rows=bytearray()
    data=bytearray()
    for cp,advance,off,n in index:
        if cp>=0xe000 or (allowed and chr(cp) not in allowed):continue
        rows+=struct.pack('<HBBI',cp,advance,0,len(data))
        data+=raw[off:off+n]
    return struct.pack('<I',len(rows)//8)+rows+data
chars = set(chr(i) for i in range(32,127)) | set("·…￥¥°在线离开线请连接电脑等待更新中额度剩余工作休息摄像头模块返回就绪轻触唤醒空闲今日命中率用量刷新滑动屏幕电池扩展板主机运行忙碌完成摇杆灯光声音静音麦克风时分秒下载看不到数据未插入已按住拍照释放召唤双击切换左侧右所有暂停无人充电温度滑查看详情状态咖啡计器分钟取消开始继续结束番茄专注新增模型缓存使用尚未启动本地断开已就绪轻点互动手指左右滑页面连接中暂无可用信息今日待办执行路任务休眠通知升级恢复存储系统下亮调试画面蓝牙按钮关闭开启相机按钮滑动翻页双击回到主页模式")
for f in (project/'lua').glob('*.lua'):chars.update(f.read_text(encoding='utf8'))
rom=pack(chars)
(project/'main/font.inc').write_text(',\n'.join(','.join(map(str,rom[k:k+32])) for k in range(0,len(rom),32))+'\n')
(project/'host/font.bin').write_bytes(pack(None))
print(len(rom),len(pack(None)))
