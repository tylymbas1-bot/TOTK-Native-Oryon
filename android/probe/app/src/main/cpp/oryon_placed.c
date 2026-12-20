// Oryon: independent placed-memory validation, using only self-owned memory.
#define VK_NO_PROTOTYPES
#include <vulkan/vulkan.h>
#include <stdbool.h>
#include <stdint.h>
#include <sys/mman.h>
#include <unistd.h>
#include <time.h>
#include "sb.h"

#define TEST_SIZE (16u * 1024u * 1024u)
#define BLOCK 4096u
#define ROUNDS 8

static double clock_s(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (double)t.tv_sec + (double)t.tv_nsec / 1e9;
}

// false only if a submitted command's completion is unknown; caller must preserve device/instance.
bool oryon_placed_probe(Sb *b, VkPhysicalDevice pd, PFN_vkCreateDevice create,
                         PFN_vkGetDeviceProcAddr get, uint32_t family,
                         const VkPhysicalDeviceMemoryProperties *mp, uint64_t align, bool bda) {
    sb_printf(b, "\n== Oryon placed-memory validation (16 MiB, %d coherency rounds)\n", ROUNDS);
    long page=sysconf(_SC_PAGESIZE);
    if (page<=0 || !align || (align & (align-1)) || align > (64ull<<20)) {
        sb_printf(b,"Unsupported placed-map alignment %llu\n",(unsigned long long)align); return true;
    }
    if ((uint64_t)page>align) align=(uint64_t)page;
    const char *extensions[]={VK_KHR_MAP_MEMORY_2_EXTENSION_NAME,VK_EXT_MAP_MEMORY_PLACED_EXTENSION_NAME};
    VkPhysicalDeviceVulkan12Features f12={.sType=VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES,
        .bufferDeviceAddress=bda};
    VkPhysicalDeviceMapMemoryPlacedFeaturesEXT f={.sType=VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MAP_MEMORY_PLACED_FEATURES_EXT,
        .memoryMapPlaced=VK_TRUE,.pNext=bda ? &f12 : NULL};
    float prio=1;
    VkDeviceQueueCreateInfo qi={.sType=VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO,
        .queueFamilyIndex=family,.queueCount=1,.pQueuePriorities=&prio};
    VkDeviceCreateInfo di={.sType=VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO,.pNext=&f,
        .queueCreateInfoCount=1,.pQueueCreateInfos=&qi,.enabledExtensionCount=2,.ppEnabledExtensionNames=extensions};
    VkDevice dev=VK_NULL_HANDLE;
    VkResult r=create(pd,&di,NULL,&dev);
    sb_printf(b,"Create placed-map device: VkResult %d\n",r);
    if (r!=VK_SUCCESS) return true;
    PFN_vkDestroyDevice destroy=(PFN_vkDestroyDevice)get(dev,"vkDestroyDevice");
#define LOAD(fn) PFN_##fn fn=(PFN_##fn)get(dev,#fn); if (!fn) { sb_printf(b,"Missing " #fn "\n"); if (destroy) destroy(dev,NULL); return true; }
    LOAD(vkGetDeviceQueue)
    LOAD(vkCreateBuffer)
    LOAD(vkDestroyBuffer)
    LOAD(vkGetBufferMemoryRequirements)
    LOAD(vkAllocateMemory)
    LOAD(vkFreeMemory)
    LOAD(vkBindBufferMemory)
    LOAD(vkMapMemory2KHR)
    LOAD(vkUnmapMemory)
    LOAD(vkCreateCommandPool)
    LOAD(vkDestroyCommandPool)
    LOAD(vkAllocateCommandBuffers)
    LOAD(vkBeginCommandBuffer)
    LOAD(vkEndCommandBuffer)
    LOAD(vkCmdPipelineBarrier)
    LOAD(vkCmdCopyBuffer)
    LOAD(vkCmdFillBuffer)
    LOAD(vkCreateFence)
    LOAD(vkDestroyFence)
    LOAD(vkResetFences)
    LOAD(vkQueueSubmit)
    LOAD(vkWaitForFences)
#undef LOAD
    VkQueue q=VK_NULL_HANDLE;
    vkGetDeviceQueue(dev,family,0,&q);
    VkBuffer buf=VK_NULL_HANDLE;
    VkDeviceMemory mem=VK_NULL_HANDLE;
    VkCommandPool pool=VK_NULL_HANDLE;
    VkCommandBuffer cmd=VK_NULL_HANDLE;
    VkFence fence=VK_NULL_HANDLE;
    void *mapped=NULL;
    bool did_map=false;
    const char *stage="create buffer";
    VkBufferCreateInfo bi={.sType=VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO,.size=TEST_SIZE,
        .usage=VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT | VK_BUFFER_USAGE_STORAGE_BUFFER_BIT |
               VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | VK_BUFFER_USAGE_INDEX_BUFFER_BIT | VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT |
               (bda ? VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT : 0), .sharingMode=VK_SHARING_MODE_EXCLUSIVE};
    if ((r=vkCreateBuffer(dev,&bi,NULL,&buf))!=VK_SUCCESS) goto done;
    VkMemoryRequirements mr;
    vkGetBufferMemoryRequirements(dev,buf,&mr);
    uint32_t type=UINT32_MAX;
    const VkMemoryPropertyFlags need=VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT|VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
    for (uint32_t i=0;i<mp->memoryTypeCount;i++) {
        VkMemoryPropertyFlags flags=mp->memoryTypes[i].propertyFlags;
        if (!(mr.memoryTypeBits&(1u<<i)) || (flags&need)!=need) continue;
        type=i;
        if (flags&VK_MEMORY_PROPERTY_HOST_CACHED_BIT) break;
    }
    if (type==UINT32_MAX) {sb_printf(b,"No coherent CPU-visible type for runtime-style buffer.\n"); goto done;}
    sb_printf(b,"Chosen type %u flags=0x%x; requirement=%llu bytes; placed alignment=%llu\n",
              type,mp->memoryTypes[type].propertyFlags,(unsigned long long)mr.size,(unsigned long long)align);
    if (mr.size<TEST_SIZE || mr.size>(64ull<<20)) {sb_printf(b,"Unexpected size, skipping.\n"); goto done;}
    VkMemoryAllocateFlagsInfo af={.sType=VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_FLAGS_INFO,.flags=VK_MEMORY_ALLOCATE_DEVICE_ADDRESS_BIT};
    // VK_WHOLE_SIZE placed maps require allocationSize aligned to minPlacedMemoryMapAlignment.
    VkDeviceSize allocation_size=(mr.size+align-1)&~(align-1);
    VkMemoryAllocateInfo ai={.sType=VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO,.pNext=bda ? &af:NULL,
        .allocationSize=allocation_size,.memoryTypeIndex=type};
    stage="allocation and bind";
    if ((r=vkAllocateMemory(dev,&ai,NULL,&mem))!=VK_SUCCESS || (r=vkBindBufferMemory(dev,buf,mem,0))!=VK_SUCCESS) goto done;
    // Reserve our own address range. Never ask the driver to replace arbitrary process mappings.
    size_t map_size=(size_t)allocation_size;
    size_t reserve_size=map_size+(size_t)align;
    void *base=mmap(NULL,reserve_size,PROT_NONE,MAP_PRIVATE|MAP_ANONYMOUS,-1,0);
    if (base==MAP_FAILED) {sb_printf(b,"Address reservation failed.\n"); goto done;}
    uintptr_t target=((uintptr_t)base+align-1)&~(align-1);
    size_t before=target-(uintptr_t)base, after=reserve_size-before-map_size;
    if (before) munmap(base,before);
    if (after) munmap((void *)(target+map_size),after);
    VkMemoryMapPlacedInfoEXT pl={.sType=VK_STRUCTURE_TYPE_MEMORY_MAP_PLACED_INFO_EXT,.pPlacedAddress=(void *)target};
    VkMemoryMapInfoKHR mi={.sType=VK_STRUCTURE_TYPE_MEMORY_MAP_INFO_KHR,.pNext=&pl,
        .flags=VK_MEMORY_MAP_PLACED_BIT_EXT,.memory=mem,.offset=0,.size=VK_WHOLE_SIZE};
    stage="placed map";
    double t0=clock_s();
    r=vkMapMemory2KHR(dev,&mi,&mapped);
    double map_ms=(clock_s()-t0)*1000;
    did_map=r==VK_SUCCESS;
    sb_printf(b,"vkMapMemory2KHR: VkResult %d, requested address match=%s, time=%.3f ms\n",
              r,mapped==(void *)target && did_map ? "YES":"NO",map_ms);
    // On a failed/rejected map, do not unmap a potentially replaced address range ourselves.
    if (!did_map || mapped!=(void *)target) goto done;
    if (bda) {
        PFN_vkGetBufferDeviceAddress addr=(PFN_vkGetBufferDeviceAddress)get(dev,"vkGetBufferDeviceAddress");
        VkBufferDeviceAddressInfo info={.sType=VK_STRUCTURE_TYPE_BUFFER_DEVICE_ADDRESS_INFO,.buffer=buf};
        sb_printf(b,"Buffer device address nonzero: %s\n",addr && addr(dev,&info) ? "YES":"NO");
    } else sb_printf(b,"Buffer device address not enabled.\n");
    VkCommandPoolCreateInfo pi={.sType=VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO,.queueFamilyIndex=family};
    stage="command pool";
    if ((r=vkCreateCommandPool(dev,&pi,NULL,&pool))!=VK_SUCCESS) goto done;
    VkCommandBufferAllocateInfo ci={.sType=VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO,
        .commandPool=pool,.level=VK_COMMAND_BUFFER_LEVEL_PRIMARY,.commandBufferCount=1};
    if ((r=vkAllocateCommandBuffers(dev,&ci,&cmd))!=VK_SUCCESS) goto done;
    VkFenceCreateInfo fi={.sType=VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
    if ((r=vkCreateFence(dev,&fi,NULL,&fence))!=VK_SUCCESS) goto done;
    VkCommandBufferBeginInfo begin={.sType=VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    stage="record";
    if ((r=vkBeginCommandBuffer(cmd,&begin))!=VK_SUCCESS) goto done;
    VkMemoryBarrier h2g={.sType=VK_STRUCTURE_TYPE_MEMORY_BARRIER,.srcAccessMask=VK_ACCESS_HOST_WRITE_BIT,
        .dstAccessMask=VK_ACCESS_TRANSFER_READ_BIT | VK_ACCESS_TRANSFER_WRITE_BIT};
    vkCmdPipelineBarrier(cmd,VK_PIPELINE_STAGE_HOST_BIT,VK_PIPELINE_STAGE_TRANSFER_BIT,0,1,&h2g,0,NULL,0,NULL);
    VkBufferCopy cp={.srcOffset=0,.dstOffset=BLOCK,.size=BLOCK};
    vkCmdCopyBuffer(cmd,buf,buf,1,&cp); // distinct, non-overlapping regions
    vkCmdFillBuffer(cmd,buf,2*BLOCK,BLOCK,0x5aa55aa5u);
    VkMemoryBarrier g2h={.sType=VK_STRUCTURE_TYPE_MEMORY_BARRIER,.srcAccessMask=VK_ACCESS_TRANSFER_WRITE_BIT,
        .dstAccessMask=VK_ACCESS_HOST_READ_BIT};
    vkCmdPipelineBarrier(cmd,VK_PIPELINE_STAGE_TRANSFER_BIT,VK_PIPELINE_STAGE_HOST_BIT,0,1,&g2h,0,NULL,0,NULL);
    if ((r=vkEndCommandBuffer(cmd))!=VK_SUCCESS) goto done;
    VkSubmitInfo si={.sType=VK_STRUCTURE_TYPE_SUBMIT_INFO,.commandBufferCount=1,.pCommandBuffers=&cmd};
    uint8_t *p=mapped;
    unsigned src_pass=0,fill_pass=0;
    for (unsigned round=0;round<ROUNDS;round++) {
        for (size_t j=0;j<BLOCK;j++) p[j]=(uint8_t)(j*7+round*13+3);
        memset(p+BLOCK,0,BLOCK*2);
        // Read destination cache lines before GPU writes, to detect stale CPU cache data.
        volatile uint8_t sink=0;
        for (size_t j=BLOCK;j<3*BLOCK;j+=64) sink^=((volatile uint8_t *)p)[j];
        (void)sink;
        stage="reset fence";
        if ((r=vkResetFences(dev,1,&fence))!=VK_SUCCESS) goto done;
        stage="submit";
        if ((r=vkQueueSubmit(q,1,&si,fence))!=VK_SUCCESS) goto done;
        stage="wait fence";
        r=vkWaitForFences(dev,1,&fence,VK_TRUE,2000000000ull);
        if (r!=VK_SUCCESS && r!=VK_ERROR_DEVICE_LOST) {
            sb_printf(b,"Fence wait failed (%d); preserving pending resources until process exit.\n",r);
            return false;
        }
        if (r!=VK_SUCCESS) goto done;
        bool src=true,fill=true;
        for (size_t j=0;j<BLOCK;j++) {
            if (p[BLOCK+j]!=(uint8_t)(j*7+round*13+3)) src=false;
            uint8_t expect=(j&1)?0x5a:0xa5;
            if (p[2*BLOCK+j]!=expect) fill=false;
        }
        src_pass+=src;fill_pass+=fill;
    }
    sb_printf(b,"CPU->GPU->CPU copy: %u/%d; GPU fill visible to CPU: %u/%d\n",src_pass,ROUNDS,fill_pass,ROUNDS);
    sb_printf(b,"Placed memory coherency: %s\n",src_pass==ROUNDS && fill_pass==ROUNDS ? "PASS":"FAIL");
done:
    if (r!=VK_SUCCESS) sb_printf(b,"Stopped at %s: VkResult %d\n",stage,r);
    if (fence) vkDestroyFence(dev,fence,NULL);
    if (pool) vkDestroyCommandPool(dev,pool,NULL);
    if (did_map) vkUnmapMemory(dev,mem);
    if (buf) vkDestroyBuffer(dev,buf,NULL);
    if (mem) vkFreeMemory(dev,mem,NULL);
    if (destroy) destroy(dev,NULL);
    return true;
}
