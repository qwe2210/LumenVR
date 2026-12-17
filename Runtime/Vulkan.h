#pragma once
#include <dlfcn.h>
#include <vector>
#include <algorithm>
#include <cstring>

// Dispatch through the application's loader. A VkDevice created by a loader
// cannot be passed to another copy of MoltenVK bundled with a different app.
struct VulkanDispatch {
    PFN_vkGetInstanceProcAddr get=nullptr;
    VkInstance instance=VK_NULL_HANDLE;
    VkPhysicalDevice physical=VK_NULL_HANDLE;
    VkDevice logical=VK_NULL_HANDLE;
    VkQueue queue=VK_NULL_HANDLE;
    VkPhysicalDeviceMemoryProperties memory{};
    PFN_vkCreateImage createImage=nullptr;
    PFN_vkGetImageMemoryRequirements requirements=nullptr;
    PFN_vkAllocateMemory allocate=nullptr;
    PFN_vkBindImageMemory bind=nullptr;
    PFN_vkDestroyImage destroyImage=nullptr;
    PFN_vkFreeMemory freeMemory=nullptr;
    PFN_vkExportMetalObjectsEXT exportMetal=nullptr;
    PFN_vkQueueWaitIdle wait=nullptr;
    bool subset=false;
    static constexpr const char* portability="VK_KHR_portability_subset";
    template<class P> P proc(const char* name){return reinterpret_cast<P>(get(instance,name));}
    bool supports(VkPhysicalDevice gpu){
        auto list=proc<PFN_vkEnumerateDeviceExtensionProperties>("vkEnumerateDeviceExtensionProperties");
        uint32_t n=0;
        if(!list||list(gpu,nullptr,&n,nullptr)!=VK_SUCCESS)return false;
        std::vector<VkExtensionProperties> exts(n);
        if(list(gpu,nullptr,&n,exts.data())!=VK_SUCCESS)return false;
        bool metal=false;subset=false;
        for(auto& ext:exts){
            if(!strcmp(ext.extensionName,VK_EXT_METAL_OBJECTS_EXTENSION_NAME))metal=true;
            if(!strcmp(ext.extensionName,portability))subset=true;
        }
        return metal;
    }
    XrResult pick(VkInstance in,VkPhysicalDevice* out){
        if(!in||!out)return XR_ERROR_VALIDATION_FAILURE;
        if(!get)get=reinterpret_cast<PFN_vkGetInstanceProcAddr>(dlsym(RTLD_DEFAULT,"vkGetInstanceProcAddr"));
        if(!get)return XR_ERROR_GRAPHICS_DEVICE_INVALID;
        instance=in;
        auto list=proc<PFN_vkEnumeratePhysicalDevices>("vkEnumeratePhysicalDevices");
        uint32_t count=0;
        if(!list||list(in,&count,nullptr)!=VK_SUCCESS || !count)return XR_ERROR_GRAPHICS_DEVICE_INVALID;
        std::vector<VkPhysicalDevice> devices(count);
        if(list(in,&count,devices.data())!=VK_SUCCESS)return XR_ERROR_GRAPHICS_DEVICE_INVALID;
        for(auto candidate:devices)if(supports(candidate)){
            physical=candidate;*out=candidate;return XR_SUCCESS;
        }
        return XR_ERROR_GRAPHICS_DEVICE_INVALID;
    }
    bool attach(const XrGraphicsBindingVulkanKHR& b){
        if(!b.instance||!b.device||!b.physicalDevice||b.physicalDevice!=physical||b.instance!=instance||!get)return false;
        auto family=proc<PFN_vkGetPhysicalDeviceQueueFamilyProperties>("vkGetPhysicalDeviceQueueFamilyProperties");
        auto mem=proc<PFN_vkGetPhysicalDeviceMemoryProperties>("vkGetPhysicalDeviceMemoryProperties");
        auto getDev=proc<PFN_vkGetDeviceProcAddr>("vkGetDeviceProcAddr");
        if(!family||!mem||!getDev)return false;
        uint32_t n=0;family(physical,&n,nullptr);
        if(b.queueFamilyIndex>=n)return false;
        std::vector<VkQueueFamilyProperties> families(n);family(physical,&n,families.data());
        auto& f=families[b.queueFamilyIndex];
        if(!(f.queueFlags&VK_QUEUE_GRAPHICS_BIT)||b.queueIndex>=f.queueCount)return false;
        logical=b.device;mem(physical,&memory);
        PFN_vkGetDeviceQueue getQueue=nullptr;
#define LUMEN_LOAD(field,cmd) field=reinterpret_cast<PFN_##cmd>(getDev(logical,#cmd));if(!field)return false
        LUMEN_LOAD(getQueue,vkGetDeviceQueue);
        LUMEN_LOAD(createImage,vkCreateImage);
        LUMEN_LOAD(requirements,vkGetImageMemoryRequirements);
        LUMEN_LOAD(allocate,vkAllocateMemory);
        LUMEN_LOAD(bind,vkBindImageMemory);
        LUMEN_LOAD(destroyImage,vkDestroyImage);
        LUMEN_LOAD(freeMemory,vkFreeMemory);
        LUMEN_LOAD(exportMetal,vkExportMetalObjectsEXT);
        LUMEN_LOAD(wait,vkQueueWaitIdle);
#undef LUMEN_LOAD
        queue=VK_NULL_HANDLE;getQueue(logical,b.queueFamilyIndex,b.queueIndex,&queue);
        return queue!=VK_NULL_HANDLE;
    }
};
static VulkanDispatch vk;
struct VulkanImages {
    VkImage images[3]{};
    VkDeviceMemory allocations[3]{};
    bool create(const XrSwapchainCreateInfo& c,id<MTLDevice> gpu,id<MTLTexture> __strong tex[3]){
        VkExportMetalObjectCreateInfoEXT request{VK_STRUCTURE_TYPE_EXPORT_METAL_OBJECT_CREATE_INFO_EXT};
        request.exportObjectType=VK_EXPORT_METAL_OBJECT_TYPE_METAL_TEXTURE_BIT_EXT;
        VkImageCreateInfo ci{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO,&request};
        ci.imageType=VK_IMAGE_TYPE_2D;ci.format=static_cast<VkFormat>(c.format);
        ci.extent={c.width,c.height,1};ci.arrayLayers=c.arraySize;ci.mipLevels=1;
        ci.samples=VK_SAMPLE_COUNT_1_BIT;ci.tiling=VK_IMAGE_TILING_OPTIMAL;
        bool depth=ci.format==VK_FORMAT_D32_SFLOAT;
        if(depth)ci.pNext=nullptr;
        ci.usage=(depth?VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT:VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT)|VK_IMAGE_USAGE_SAMPLED_BIT;
        if(c.usageFlags&XR_SWAPCHAIN_USAGE_TRANSFER_DST_BIT)ci.usage|=VK_IMAGE_USAGE_TRANSFER_DST_BIT;
        if(c.usageFlags&XR_SWAPCHAIN_USAGE_TRANSFER_SRC_BIT)ci.usage|=VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
        if(c.usageFlags&XR_SWAPCHAIN_USAGE_UNORDERED_ACCESS_BIT)ci.usage|=VK_IMAGE_USAGE_STORAGE_BIT;
        if(c.usageFlags&XR_SWAPCHAIN_USAGE_INPUT_ATTACHMENT_BIT_KHR)ci.usage|=VK_IMAGE_USAGE_INPUT_ATTACHMENT_BIT;
        if(c.usageFlags&XR_SWAPCHAIN_USAGE_MUTABLE_FORMAT_BIT)ci.flags|=VK_IMAGE_CREATE_MUTABLE_FORMAT_BIT;
        ci.sharingMode=VK_SHARING_MODE_EXCLUSIVE;ci.initialLayout=VK_IMAGE_LAYOUT_UNDEFINED;
        const unsigned count=c.createFlags&XR_SWAPCHAIN_CREATE_STATIC_IMAGE_BIT?1:3;
        for(unsigned j=0;j<count;j++){
            if(vk.createImage(vk.logical,&ci,nullptr,&images[j])!=VK_SUCCESS)return false;
            VkMemoryRequirements r{};vk.requirements(vk.logical,images[j],&r);
            VkMemoryAllocateInfo ai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
            ai.allocationSize=r.size;ai.memoryTypeIndex=UINT32_MAX;
            for(uint32_t k=0;k<vk.memory.memoryTypeCount;++k)if((1u<<k)&r.memoryTypeBits){
                ai.memoryTypeIndex=k;
                if(vk.memory.memoryTypes[k].propertyFlags&VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT)break;
            }
            if(ai.memoryTypeIndex==UINT32_MAX || vk.allocate(vk.logical,&ai,nullptr,&allocations[j])!=VK_SUCCESS ||
                vk.bind(vk.logical,images[j],allocations[j],0)!=VK_SUCCESS)return false;
            if(depth)continue;
            VkExportMetalTextureInfoEXT obj{VK_STRUCTURE_TYPE_EXPORT_METAL_TEXTURE_INFO_EXT};
            obj.image=images[j];obj.plane=VK_IMAGE_ASPECT_PLANE_0_BIT;
            VkExportMetalObjectsInfoEXT info{VK_STRUCTURE_TYPE_EXPORT_METAL_OBJECTS_INFO_EXT,&obj};
            vk.exportMetal(vk.logical,&info);
            tex[j]=obj.mtlTexture;
            if(!tex[j]||tex[j].device.registryID!=gpu.registryID)return false;
        }
        return true;
    }
    ~VulkanImages(){
        for(unsigned j=0;j<3;j++){
            if(images[j])vk.destroyImage(vk.logical,images[j],nullptr);
            if(allocations[j])vk.freeMemory(vk.logical,allocations[j],nullptr);
        }
    }
};
static XrResult extensionString(const char* text,uint32_t cap,uint32_t* n,char* out){
    if(!n||(cap&&!out))return XR_ERROR_VALIDATION_FAILURE;
    *n=uint32_t(strlen(text)+1);
    if(!cap)return XR_SUCCESS;
    if(cap<*n)return XR_ERROR_SIZE_INSUFFICIENT;
    memcpy(out,text,*n);return XR_SUCCESS;
}
XrResult xrGetVulkanInstanceExtensionsKHR(XrInstance,XrSystemId,uint32_t cap,uint32_t*n,char*out){
    // Legacy callers using the Vulkan loader opt into portability enumeration
    // themselves. Directly linked MoltenVK does not need that loader extension.
    return extensionString("",cap,n,out);
}
XrResult xrGetVulkanDeviceExtensionsKHR(XrInstance,XrSystemId,uint32_t cap,uint32_t*n,char*out){
    return extensionString(vk.subset?"VK_EXT_metal_objects VK_KHR_portability_subset":"VK_EXT_metal_objects",cap,n,out);
}
XrResult xrGetVulkanGraphicsDeviceKHR(XrInstance,XrSystemId,VkInstance in,VkPhysicalDevice*out){
    return vk.pick(in,out);
}
XrResult xrGetVulkanGraphicsDevice2KHR(XrInstance,const XrVulkanGraphicsDeviceGetInfoKHR*info,VkPhysicalDevice*out){
    if(!info)return XR_ERROR_VALIDATION_FAILURE;
    return vk.pick(info->vulkanInstance,out);
}
static void includeExtension(std::vector<const char*>& names,const char* extra){
    for(auto name:names)if(!strcmp(name,extra))return;
    names.push_back(extra);
}
XrResult xrCreateVulkanInstanceKHR(XrInstance,const XrVulkanInstanceCreateInfoKHR*info,VkInstance*out,VkResult*result){
    if(!info||!info->pfnGetInstanceProcAddr||!info->vulkanCreateInfo||!out||!result)return XR_ERROR_VALIDATION_FAILURE;
    auto get=info->pfnGetInstanceProcAddr;
    auto create=reinterpret_cast<PFN_vkCreateInstance>(get(nullptr,"vkCreateInstance"));
    auto list=reinterpret_cast<PFN_vkEnumerateInstanceExtensionProperties>(get(nullptr,"vkEnumerateInstanceExtensionProperties"));
    if(!create||!list)return XR_ERROR_GRAPHICS_DEVICE_INVALID;
    auto c=*info->vulkanCreateInfo;
    std::vector<const char*> names;
    for(uint32_t j=0;j<c.enabledExtensionCount;j++)includeExtension(names,c.ppEnabledExtensionNames[j]);
    uint32_t n=0;
    if(list(nullptr,&n,nullptr)==VK_SUCCESS){
        std::vector<VkExtensionProperties> exts(n);
        if(list(nullptr,&n,exts.data())==VK_SUCCESS)for(auto& e:exts){
            if(!strcmp(e.extensionName,VK_KHR_PORTABILITY_ENUMERATION_EXTENSION_NAME)){
                includeExtension(names,VK_KHR_PORTABILITY_ENUMERATION_EXTENSION_NAME);
                c.flags|=VK_INSTANCE_CREATE_ENUMERATE_PORTABILITY_BIT_KHR;
            }
            if(!strcmp(e.extensionName,VK_KHR_GET_PHYSICAL_DEVICE_PROPERTIES_2_EXTENSION_NAME))
                includeExtension(names,VK_KHR_GET_PHYSICAL_DEVICE_PROPERTIES_2_EXTENSION_NAME);
        }
    }
    c.enabledExtensionCount=uint32_t(names.size());c.ppEnabledExtensionNames=names.data();
    *result=create(&c,info->vulkanAllocator,out);
    if(*result==VK_SUCCESS){vk.get=get;vk.instance=*out;}
    return XR_SUCCESS;
}
XrResult xrCreateVulkanDeviceKHR(XrInstance,const XrVulkanDeviceCreateInfoKHR*info,VkDevice*out,VkResult*result){
    if(!info||!info->pfnGetInstanceProcAddr||!info->vulkanCreateInfo||!out||!result)return XR_ERROR_VALIDATION_FAILURE;
    if(!vk.instance||!vk.physical||info->vulkanPhysicalDevice!=vk.physical)return XR_ERROR_GRAPHICS_DEVICE_INVALID;
    auto create=reinterpret_cast<PFN_vkCreateDevice>(info->pfnGetInstanceProcAddr(vk.instance,"vkCreateDevice"));
    if(!create)return XR_ERROR_GRAPHICS_DEVICE_INVALID;
    auto c=*info->vulkanCreateInfo;
    std::vector<const char*> names;
    for(uint32_t j=0;j<c.enabledExtensionCount;j++)includeExtension(names,c.ppEnabledExtensionNames[j]);
    includeExtension(names,VK_EXT_METAL_OBJECTS_EXTENSION_NAME);
    if(vk.subset)includeExtension(names,VulkanDispatch::portability);
    c.enabledExtensionCount=uint32_t(names.size());c.ppEnabledExtensionNames=names.data();
    *result=create(vk.physical,&c,info->vulkanAllocator,out);
    return XR_SUCCESS;
}
