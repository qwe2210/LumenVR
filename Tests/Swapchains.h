#pragma once
// Exercise the public Khronos loader rather than internal runtime functions.
static void probeSwapchains(XrSession session,int64_t half,int64_t depth){
    for(auto fmt:{half,depth}){
        XrSwapchainCreateInfo sc{XR_TYPE_SWAPCHAIN_CREATE_INFO};
        sc.usageFlags=fmt==depth?XR_SWAPCHAIN_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT:XR_SWAPCHAIN_USAGE_COLOR_ATTACHMENT_BIT;
        sc.format=fmt;sc.arraySize=2;sc.width=128;sc.height=96;
        sc.sampleCount=sc.faceCount=sc.mipCount=1;
        sc.createFlags=XR_SWAPCHAIN_CREATE_STATIC_IMAGE_BIT;
        XrSwapchain handle{};
        XR(xrCreateSwapchain(session,&sc,&handle));
        uint32_t count=0,idx=42;
        XR(xrEnumerateSwapchainImages(handle,0,&count,nullptr));CHECK(count==1);
        XrSwapchainImageAcquireInfo ac{XR_TYPE_SWAPCHAIN_IMAGE_ACQUIRE_INFO};
        XrSwapchainImageWaitInfo wi{XR_TYPE_SWAPCHAIN_IMAGE_WAIT_INFO,nullptr,XR_INFINITE_DURATION};
        XrSwapchainImageReleaseInfo re{XR_TYPE_SWAPCHAIN_IMAGE_RELEASE_INFO};
        CHECK(xrWaitSwapchainImage(handle,&wi)==XR_ERROR_CALL_ORDER_INVALID);
        XR(xrAcquireSwapchainImage(handle,&ac,&idx));CHECK(idx==0);
        CHECK(xrReleaseSwapchainImage(handle,&re)==XR_ERROR_CALL_ORDER_INVALID);
        XR(xrWaitSwapchainImage(handle,&wi));
        CHECK(xrWaitSwapchainImage(handle,&wi)==XR_ERROR_CALL_ORDER_INVALID);
        XR(xrReleaseSwapchainImage(handle,&re));
        CHECK(xrAcquireSwapchainImage(handle,&ac,&idx)==XR_ERROR_CALL_ORDER_INVALID);
        XR(xrDestroySwapchain(handle));
        sc.usageFlags=fmt==depth?XR_SWAPCHAIN_USAGE_COLOR_ATTACHMENT_BIT:XR_SWAPCHAIN_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT;
        CHECK(xrCreateSwapchain(session,&sc,&handle)==XR_ERROR_SWAPCHAIN_FORMAT_UNSUPPORTED);
    }
    fprintf(stderr,"Static color, depth and image ordering OK\n");
}
