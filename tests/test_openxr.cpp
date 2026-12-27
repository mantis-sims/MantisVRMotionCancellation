// Drives the layer against a fake runtime.
#include "../src/layer.cpp"
#include <cassert>
static XrPosef head{{0,0,0,1},{0,1.2f,0}};
static XrSpace V1=(XrSpace)1, L1=(XrSpace)2, AV=(XrSpace)3, AL=(XrSpace)4;
static V submitted[2];
XrResult XRAPI_CALL fLocate(XrSpace s, XrSpace b, XrTime, XrSpaceLocation* o){
    o->locationFlags=15; o->pose={{0,0,0,1},{0,0,0}};
    if((s==V1||s==AV)&&(b==L1||b==AL)) o->pose=head;
    return XR_SUCCESS; }
XrResult XRAPI_CALL fViews(XrSession,const XrViewLocateInfo*,XrViewState* st,uint32_t,uint32_t* n,XrView* v){
    st->viewStateFlags=15; *n=2;
    for(int i=0;i<2;i++){ v[i].pose=head; v[i].pose.position=add(head.position,rot(head.orientation,{i?0.032f:-0.032f,0,0})); }
    return XR_SUCCESS; }
XrResult XRAPI_CALL fEnd(XrSession,const XrFrameEndInfo* i){
    auto p=(const XrCompositionLayerProjection*)i->layers[0];
    for(int k=0;k<2;k++) submitted[k]=p->views[k].pose.position;
    return XR_SUCCESS; }
static bool near(V a,V b){ return std::fabs(a.x-b.x)<1e-5&&std::fabs(a.y-b.y)<1e-5&&std::fabs(a.z-b.z)<1e-5; }
int main(){
    nextLocateSpace=fLocate; nextLocateViews=fViews; nextEndFrame=fEnd;
    myView=V1; myLocal=L1; refSpaces[AV]=XR_REFERENCE_SPACE_TYPE_VIEW; refSpaces[AL]=XR_REFERENCE_SPACE_TYPE_LOCAL;
    cfg.smooth=0; cfg.waitWorn=0; cfg.delaySeconds=0; cfg.neckUp=cfg.neckForward=0;
    XrViewLocateInfo li{XR_TYPE_VIEW_LOCATE_INFO}; li.space=AL; li.displayTime=1;
    XrViewState st{XR_TYPE_VIEW_STATE}; XrView v[2]; uint32_t n;
    hkLocateViews(0,&li,&st,2,&n,v);                        // lock here
    head.position={0.3f,1.5f,-0.2f}; head.orientation={0,0.3826834f,0,0.9238795f};  // move + yaw 45
    li.displayTime=2; hkLocateViews(0,&li,&st,2,&n,v);
    V c={(v[0].pose.position.x+v[1].pose.position.x)/2,(v[0].pose.position.y+v[1].pose.position.y)/2,(v[0].pose.position.z+v[1].pose.position.z)/2};
    assert(near(c,{0,1.2f,0}));                             // position locked
    assert(near(sub(v[1].pose.position,v[0].pose.position),rot(head.orientation,{0.064f,0,0}))); // IPD rotates
    XrSpaceLocation sl{XR_TYPE_SPACE_LOCATION}; hkLocateSpace(AV,AL,2,&sl);
    assert(near(sl.pose.position,{0,1.2f,0}) && sl.pose.orientation.y==head.orientation.y);
    XrCompositionLayerProjectionView pv[2]={{XR_TYPE_COMPOSITION_LAYER_PROJECTION_VIEW},{XR_TYPE_COMPOSITION_LAYER_PROJECTION_VIEW}};
    pv[0].pose=v[0].pose; pv[1].pose=v[1].pose;
    XrCompositionLayerProjection p{XR_TYPE_COMPOSITION_LAYER_PROJECTION}; p.space=AL; p.viewCount=2; p.views=pv;
    const XrCompositionLayerBaseHeader* ls[]={(XrCompositionLayerBaseHeader*)&p};
    XrFrameEndInfo fe{XR_TYPE_FRAME_END_INFO}; fe.displayTime=2; fe.layerCount=1; fe.layers=ls;
    hkEndFrame(0,&fe);
    assert(near(submitted[0],add(head.position,rot(head.orientation,{-0.032f,0,0})))); // real pose restored
    assert(near(pv[0].pose.position,v[0].pose.position));   // app's data untouched
    cfg.enabled=false; li.displayTime=3; hkLocateViews(0,&li,&st,2,&n,v);
    auto centre=[&]{ return V{(v[0].pose.position.x+v[1].pose.position.x)/2,(v[0].pose.position.y+v[1].pose.position.y)/2,(v[0].pose.position.z+v[1].pose.position.z)/2}; };
    assert(near(centre(),{0,1.2f,0}));                      // switching off does not move the view
    head.position.x+=0.1f; li.displayTime=4; hkLocateViews(0,&li,&st,2,&n,v);
    assert(near(centre(),{0.1f,1.2f,0}));                   // and head movement is tracked again
    cfg.enabled=true; li.displayTime=5; hkLocateViews(0,&li,&st,2,&n,v);
    assert(near(centre(),{0.1f,1.2f,0}));                   // nor does switching on
    puts("ALL TESTS PASSED");
}
