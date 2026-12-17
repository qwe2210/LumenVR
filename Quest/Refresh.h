#pragma once
struct Refresh {
    bool enabled=false;
    PFN_xrGetDisplayRefreshRateFB get=nullptr;
    PFN_xrRequestDisplayRefreshRateFB request=nullptr;
    std::vector<float> rates;
    int actual=72,requested=0;
    XrTime next=0;
    void extensions(std::vector<const char*>& names){
        uint32_t count=0;
        if(XR_FAILED(xrEnumerateInstanceExtensionProperties(nullptr,0,&count,nullptr)))return;
        std::vector<XrExtensionProperties> list(count,{XR_TYPE_EXTENSION_PROPERTIES});
        if(XR_FAILED(xrEnumerateInstanceExtensionProperties(nullptr,count,&count,list.data())))return;
        for(auto& x:list)if(!strcmp(x.extensionName,XR_FB_DISPLAY_REFRESH_RATE_EXTENSION_NAME)){
            enabled=true;names.push_back(XR_FB_DISPLAY_REFRESH_RATE_EXTENSION_NAME);break;
        }
    }
    void init(XrInstance i,XrSession s){
        if(!enabled)return;
        PFN_xrEnumerateDisplayRefreshRatesFB enumerate=nullptr;
        xrGetInstanceProcAddr(i,"xrEnumerateDisplayRefreshRatesFB",(PFN_xrVoidFunction*)&enumerate);
        xrGetInstanceProcAddr(i,"xrGetDisplayRefreshRateFB",(PFN_xrVoidFunction*)&get);
        xrGetInstanceProcAddr(i,"xrRequestDisplayRefreshRateFB",(PFN_xrVoidFunction*)&request);
        uint32_t count=0;
        if(!enumerate||!get||!request||XR_FAILED(enumerate(s,0,&count,nullptr)))return;
        rates.resize(count);
        if(XR_FAILED(enumerate(s,count,&count,rates.data())))rates.clear();
        for(float rate:rates)LOG("Available display %.1f Hz",rate);
    }
    void tick(XrSession s,int wanted,XrTime now,XrDuration period,bool focus){
        if(period>0)actual=int(llround(1e9/period));
        if(!focus){requested=0;return;}
        if(!get||!request||rates.empty()||(wanted==requested&&now<next))return;
        next=now+1000000000;
        float rate=0;
        if(XR_SUCCEEDED(get(s,&rate)))actual=int(lroundf(rate));
        if(wanted==requested)return;
        requested=wanted;
        float chosen=0;
        for(float candidate:rates)if(candidate<=wanted+.1f&&candidate>chosen)chosen=candidate;
        if(chosen>0&&fabsf(chosen-rate)>.1f){
            auto result=request(s,chosen);
            LOG("Refresh %d -> %.0f Hz result %d",actual,chosen,result);
        }
    }
};
