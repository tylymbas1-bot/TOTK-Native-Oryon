// Diagnostic only. Measures completion of a bounded 4 MiB transfer, not game FPS.
#define VK_NO_PROTOTYPES
#include <vulkan/vulkan.h>
#include <stdbool.h>
#include <time.h>
#include "sb.h"
#include "oryon_stats.h"

enum { WARMUP = 16, SAMPLES = 180, BYTES = 4 * 1024 * 1024 };
static uint64_t monotonic_ns(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (uint64_t)t.tv_sec * 1000000000ull + (uint64_t)t.tv_nsec;
}
static void print_stats(Sb *b, const char *name, uint64_t *ns, size_t n) {
    OryonStats s = oryon_stats(ns, n);
    if (!n) { sb_printf(b, "%s: no samples\n", name); return; }
    sb_printf(b, "%s: n=%zu mean=%.3f p50=%.3f p95=%.3f p99=%.3f max=%.3f ms; >16.67/25/50 ms: %zu/%zu/%zu\n",
              name, n, s.mean_ms, s.p50_ms, s.p95_ms, s.p99_ms, s.max_ms,
              s.over_16ms, s.over_25ms, s.over_50ms);
}

// Only core Vulkan functions; this works apart from optional runtime capabilities.
// A false return means a fence timed out: keep outstanding device resources intact.
bool oryon_perf_probe(Sb *b, VkDevice dev, PFN_vkGetDeviceProcAddr get,
                      uint32_t family, const VkPhysicalDeviceMemoryProperties *mp,
                      uint32_t timestamp_bits, float timestamp_period) {
    sb_printf(b, "\n== Oryon synthetic transfer probe (4 MiB; %d warmup + %d measured; not FPS)\n", WARMUP, SAMPLES);
#define LOAD(fn) PFN_##fn fn = (PFN_##fn)get(dev, #fn); if (!fn) { sb_printf(b, "Missing " #fn "\n"); return true; }
    LOAD(vkGetDeviceQueue)
    LOAD(vkCreateBuffer)
    LOAD(vkDestroyBuffer)
    LOAD(vkGetBufferMemoryRequirements)
    LOAD(vkAllocateMemory)
    LOAD(vkFreeMemory)
    LOAD(vkBindBufferMemory)
    LOAD(vkCreateCommandPool)
    LOAD(vkDestroyCommandPool)
    LOAD(vkAllocateCommandBuffers)
    LOAD(vkBeginCommandBuffer)
    LOAD(vkEndCommandBuffer)
    LOAD(vkCmdFillBuffer)
    LOAD(vkCmdPipelineBarrier)
    LOAD(vkCreateFence)
    LOAD(vkDestroyFence)
    LOAD(vkResetFences)
    LOAD(vkQueueSubmit)
    LOAD(vkWaitForFences)
    LOAD(vkCreateQueryPool)
    LOAD(vkDestroyQueryPool)
    LOAD(vkCmdResetQueryPool)
    LOAD(vkCmdWriteTimestamp)
    LOAD(vkGetQueryPoolResults)
#undef LOAD
    VkQueue q = VK_NULL_HANDLE;
    vkGetDeviceQueue(dev, family, 0, &q);
    VkBuffer buffer = VK_NULL_HANDLE;
    VkDeviceMemory memory = VK_NULL_HANDLE;
    VkCommandPool pool = VK_NULL_HANDLE;
    VkCommandBuffer cmd = VK_NULL_HANDLE;
    VkFence fence = VK_NULL_HANDLE;
    VkQueryPool queries = VK_NULL_HANDLE;
    VkResult r = VK_SUCCESS;
    const char *stage = "create buffer";
    uint64_t submit[SAMPLES], complete[SAMPLES], gpu[SAMPLES];
    size_t n = 0, ngpu = 0;
    VkBufferCreateInfo bi = {.sType=VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, .size=BYTES,
        .usage=VK_BUFFER_USAGE_TRANSFER_DST_BIT, .sharingMode=VK_SHARING_MODE_EXCLUSIVE};
    if ((r=vkCreateBuffer(dev, &bi, NULL, &buffer)) != VK_SUCCESS) goto done;
    VkMemoryRequirements req;
    vkGetBufferMemoryRequirements(dev, buffer, &req);
    uint32_t type = UINT32_MAX;
    for (uint32_t i=0; i<mp->memoryTypeCount; ++i) {
        if (!(req.memoryTypeBits & (1u<<i))) continue;
        if (type == UINT32_MAX) type = i;
        if (mp->memoryTypes[i].propertyFlags & VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT) {type=i; break;}
    }
    if (type == UINT32_MAX) {sb_printf(b,"No compatible buffer memory type\n"); goto done;}
    sb_printf(b, "memory type=%u flags=0x%x, timestamp bits=%u period=%.3f ns\n",
              type, mp->memoryTypes[type].propertyFlags, timestamp_bits, timestamp_period);
    VkMemoryAllocateInfo ai = {.sType=VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO,
        .allocationSize=req.size, .memoryTypeIndex=type};
    stage="allocate/bind buffer memory";
    if ((r=vkAllocateMemory(dev,&ai,NULL,&memory)) != VK_SUCCESS ||
        (r=vkBindBufferMemory(dev,buffer,memory,0)) != VK_SUCCESS) goto done;
    VkCommandPoolCreateInfo pi={.sType=VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO, .queueFamilyIndex=family};
    stage="create command pool";
    if ((r=vkCreateCommandPool(dev,&pi,NULL,&pool)) != VK_SUCCESS) goto done;
    VkCommandBufferAllocateInfo ci={.sType=VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO,
        .commandPool=pool,.level=VK_COMMAND_BUFFER_LEVEL_PRIMARY,.commandBufferCount=1};
    stage="allocate command buffer";
    if ((r=vkAllocateCommandBuffers(dev,&ci,&cmd)) != VK_SUCCESS) goto done;
    VkFenceCreateInfo fi={.sType=VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
    stage="create fence";
    if ((r=vkCreateFence(dev,&fi,NULL,&fence)) != VK_SUCCESS) goto done;
    if (timestamp_bits > 0 && timestamp_bits <= 64 && timestamp_period > 0) {
        VkQueryPoolCreateInfo qi={.sType=VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO,
            .queryType=VK_QUERY_TYPE_TIMESTAMP,.queryCount=2};
        VkResult qr=vkCreateQueryPool(dev,&qi,NULL,&queries);
        if (qr != VK_SUCCESS) { queries=VK_NULL_HANDLE; sb_printf(b,"Timestamp pool unavailable (%d)\n",qr); }
    }
    VkCommandBufferBeginInfo begin={.sType=VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    stage="record command";
    if ((r=vkBeginCommandBuffer(cmd,&begin)) != VK_SUCCESS) goto done;
    if (queries) {
        vkCmdResetQueryPool(cmd,queries,0,2);
        vkCmdWriteTimestamp(cmd,VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,queries,0);
    }
    vkCmdFillBuffer(cmd,buffer,0,BYTES,0x55aa55aa);
    // Each submission is complete at the fence. Also make the transfer write available.
    VkMemoryBarrier barrier={.sType=VK_STRUCTURE_TYPE_MEMORY_BARRIER,
        .srcAccessMask=VK_ACCESS_TRANSFER_WRITE_BIT,.dstAccessMask=VK_ACCESS_MEMORY_READ_BIT};
    vkCmdPipelineBarrier(cmd,VK_PIPELINE_STAGE_TRANSFER_BIT,VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,0,1,&barrier,0,NULL,0,NULL);
    if (queries) vkCmdWriteTimestamp(cmd,VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT,queries,1);
    if ((r=vkEndCommandBuffer(cmd)) != VK_SUCCESS) goto done;
    VkSubmitInfo si={.sType=VK_STRUCTURE_TYPE_SUBMIT_INFO,.commandBufferCount=1,.pCommandBuffers=&cmd};
    for (int i=0; i<WARMUP+SAMPLES; ++i) {
        stage="reset fence";
        if ((r=vkResetFences(dev,1,&fence)) != VK_SUCCESS) goto done;
        uint64_t t0=monotonic_ns();
        stage="submit";
        if ((r=vkQueueSubmit(q,1,&si,fence)) != VK_SUCCESS) goto done;
        uint64_t t1=monotonic_ns();
        stage="wait fence";
        r=vkWaitForFences(dev,1,&fence,VK_TRUE,2000000000ull);
        uint64_t t2=monotonic_ns();
        if (r != VK_SUCCESS && r != VK_ERROR_DEVICE_LOST) {
            sb_printf(b,"Fence wait failed (%d); stopped; outstanding resources kept until process exit.\n",r);
            print_stats(b,"CPU vkQueueSubmit",submit,n);
            print_stats(b,"CPU submit-to-fence",complete,n);
            print_stats(b,"GPU transfer timestamp span",gpu,ngpu);
            return false; // no unsafe cleanup of a potentially pending submission
        }
        if (r != VK_SUCCESS) goto done;
        if (i<WARMUP) continue;
        submit[n]=t1-t0; complete[n++]=t2-t0;
        if (queries) {
            uint64_t ticks[2];
            if (vkGetQueryPoolResults(dev,queries,0,2,sizeof ticks,ticks,sizeof ticks[0],
                                      VK_QUERY_RESULT_64_BIT) == VK_SUCCESS) {
                uint64_t mask=timestamp_bits==64 ? UINT64_MAX : (1ull<<timestamp_bits)-1;
                double ns=(double)((ticks[1]-ticks[0])&mask)*timestamp_period;
                if (ns >= 0 && ns <= 2000000000.0) gpu[ngpu++]=(uint64_t)ns;
            }
        }
    }
done:
    if (r != VK_SUCCESS) sb_printf(b,"Stopped at %s: VkResult %d\n",stage,r);
    print_stats(b,"CPU vkQueueSubmit",submit,n);
    print_stats(b,"CPU submit-to-fence",complete,n);
    print_stats(b,"GPU transfer timestamp span",gpu,ngpu);
    if (queries) vkDestroyQueryPool(dev,queries,NULL);
    if (fence) vkDestroyFence(dev,fence,NULL);
    if (pool) vkDestroyCommandPool(dev,pool,NULL);
    if (buffer) vkDestroyBuffer(dev,buffer,NULL);
    if (memory) vkFreeMemory(dev,memory,NULL);
    return true;
}
