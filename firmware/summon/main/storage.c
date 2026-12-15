#include "summon.h"
#include "esp_littlefs.h"
#include "driver/spi_master.h"
#include "driver/gpio.h"
#include "esp_partition.h"
#include <errno.h>
#include <ctype.h>
#include <dirent.h>
#include <sys/stat.h>
#include <unistd.h>

char root_path[24];
static esp_blockdev_handle_t nand;
static esp_err_t mount_nand(void)
{
    // Use the same Dhara WL + LittleFS layout as Mosaico. Single I/O needs no QE changes.
    gpio_config_t io={.pin_bit_mask=BIT64(BSP_NAND_HOLD)|BIT64(BSP_NAND_WP),.mode=GPIO_MODE_OUTPUT};
    gpio_set_level(BSP_NAND_HOLD,1); gpio_set_level(BSP_NAND_WP,1);
    esp_err_t e=gpio_config(&io);
    if(e) return e;
    spi_bus_config_t bus={.sclk_io_num=BSP_NAND_CLK,.mosi_io_num=BSP_NAND_D,.miso_io_num=BSP_NAND_Q,
        .quadwp_io_num=-1,.quadhd_io_num=-1,.max_transfer_sz=4096};
    e=spi_bus_initialize(BSP_NAND_SPI_HOST,&bus,SPI_DMA_CH_AUTO);
    if(e)return e;
    spi_device_handle_t dev=NULL;
    spi_device_interface_config_t d={.clock_speed_hz=40000000,.spics_io_num=BSP_NAND_CS,
        .queue_size=8,.flags=SPI_DEVICE_HALFDUPLEX};
    e=spi_bus_add_device(BSP_NAND_SPI_HOST,&d,&dev);
    if(e)return e;
    spi_nand_flash_config_t cfg={.device_handle=dev,.io_mode=SPI_NAND_IO_MODE_SIO,.flags=SPI_DEVICE_HALFDUPLEX};
    e=spi_nand_flash_init_with_layers(&cfg,&nand);
    if(e)return e;
    esp_vfs_littlefs_conf_t conf={.base_path="/nand",.blockdev=nand,.format_if_mount_failed=false};
    e=esp_vfs_littlefs_register(&conf);
    if(e){nand=NULL;return e;}
    if(mkdir("/nand/summon",0755)&&errno!=EEXIST)return ESP_FAIL;
    strcpy(root_path,"/nand/summon");
    return ESP_OK;
}
void storage_init(void)
{
    sys.nand_error=mount_nand();
    sys.nand=(sys.nand_error==ESP_OK);
    sys.fs=sys.nand;
    if(sys.nand)return;
    // Only this new, dedicated NOR partition may be initialized. Never format the user's NAND.
    esp_vfs_littlefs_conf_t cfg={.base_path="/safe",.partition_label="rescue",.format_if_mount_failed=false};
    esp_err_t e=esp_vfs_littlefs_register(&cfg);
    if(e){
        const esp_partition_t *p=esp_partition_find_first(ESP_PARTITION_TYPE_DATA,ESP_PARTITION_SUBTYPE_ANY,"rescue");
        uint8_t first[128];
        if(!p || esp_partition_read(p,0,first,sizeof first))return;
        for(unsigned i=0;i<sizeof first;i++) if(first[i]!=255)return;
        cfg.format_if_mount_failed=true;
        e=esp_vfs_littlefs_register(&cfg);
    }
    if(!e){sys.fs=true;strcpy(root_path,"/safe");}
}
bool path_for(char *out,const char *name,bool internal)
{
    if(!sys.fs||!name||!*name||strlen(name)>44||strstr(name,"..")||(!internal&&name[0]=='.'))return false;
    for(const unsigned char *s=(const unsigned char*)name;*s;s++)
        if(!isalnum(*s)&&*s!='-'&&*s!='_'&&*s!='.')return false;
    snprintf(out,PATH_LEN,"%s/%s",root_path,name);
    return true;
}
uint8_t *load_file(const char *path,size_t max,size_t *size)
{
    struct stat st;
    if(stat(path,&st)||st.st_size<0||st.st_size>max)return NULL;
    uint8_t *buf=ram(st.st_size+1);
    if(!buf)return NULL;
    FILE *f=fopen(path,"rb");
    if(!f){free(buf);return NULL;}
    size_t n=fread(buf,1,st.st_size,f);fclose(f);
    if(n!=st.st_size){free(buf);return NULL;}
    *size=n;buf[n]=0;return buf;
}
bool save_file(const char *path,const void *data,size_t len)
{
    char tmp[PATH_LEN];
    if(!path_for(tmp,".saving",true))return false;
    FILE *f=fopen(tmp,"wb");
    if(!f)return false;
    bool ok=fwrite(data,1,len,f)==len;
    if(fflush(f)||fsync(fileno(f)))ok=false;
    if(fclose(f))ok=false;
    if(ok&&rename(tmp,path)==0)return true;
    unlink(tmp);return false;
}
static int read_asset(lua_State *L)
{
    char path[PATH_LEN];size_t n=0;
    if(!path_for(path,luaL_checkstring(L,1),false))return fail(L,"invalid filename");
    int offset=val(L,2,0,0,MAX_ASSET),max=val(L,3,262144,1,1048576);
    FILE *f=fopen(path,"rb");
    if(!f)return fail(L,"missing");
    char *buf=ram(max);
    if(!buf||fseek(f,offset,SEEK_SET)){fclose(f);free(buf);return fail(L,"read");}
    n=fread(buf,1,max,f);bool ok=!ferror(f);fclose(f);
    if(ok)lua_pushlstring(L,buf,n);
    free(buf);return ok?1:fail(L,"read");
}
static int write_asset(lua_State *L)
{
    char path[PATH_LEN];size_t len;
    if(!path_for(path,luaL_checkstring(L,1),false))return fail(L,"invalid filename");
    const char *data=luaL_checklstring(L,2,&len);
    return result(L,len<=MAX_ASSET&&save_file(path,data,len)?ESP_OK:ESP_FAIL);
}
static int remove_asset(lua_State *L)
{
    char path[PATH_LEN];
    return result(L,path_for(path,luaL_checkstring(L,1),false)&&!unlink(path)?ESP_OK:ESP_FAIL);
}
static int list_assets(lua_State *L)
{
    if(!sys.fs)return fail(L,"unavailable");
    DIR *d=opendir(root_path);
    if(!d)return fail(L,"open");
    struct dirent *ent;int i=0;lua_newtable(L);
    while((ent=readdir(d))&&i<2048){
        if(ent->d_name[0]=='.')continue;
        lua_pushstring(L,ent->d_name);lua_rawseti(L,-2,++i);
    }
    closedir(d);return 1;
}
static int space(lua_State *L)
{
    size_t total=0,used=0;
    if(!sys.fs)return fail(L,"unavailable");
    TRY(sys.nand?esp_littlefs_blockdev_info(nand,&total,&used):esp_littlefs_info("rescue",&total,&used));
    lua_newtable(L);integer(L,"total",total);integer(L,"used",used);str(L,"type",sys.nand?"nand":"nor");return 1;
}
void storage_lua(lua_State *L)
{
    MODULE("fs",{"read",read_asset},{"write",write_asset},{"remove",remove_asset},{"list",list_assets},{"info",space});
}

