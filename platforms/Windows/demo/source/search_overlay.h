#pragma once
#include "demo_service.h"
#include "ui_language.h"
#include <algorithm>
#include <cmath>

namespace hiface_demo {
// UI-only score retention, matching Android's 1s display and unambiguous <=300ms associations.
// Always draw current coordinates. These copies never return to SDK decisions or database writes.
class SearchOverlay {
    struct Entry { Update sample; int64_t deadline = 0; };
    std::vector<Entry> entries_;
    std::vector<HiFaceSearchCameraFaceV1> bounds_;
    int64_t key_ = -1, last_at_ = -1;
    int width_ = 0, height_ = 0;
    static float overlap(const HiFaceSearchCameraFaceV1& a, const HiFaceSearchCameraFaceV1& b) {
        if (!(a.width>0 && a.height>0 && b.width>0 && b.height>0)) return 0;
        const float w=std::max(0.f,std::min(a.x+a.width,b.x+b.width)-std::max(a.x,b.x));
        const float h=std::max(0.f,std::min(a.y+a.height,b.y+b.height)-std::max(a.y,b.y));
        const float area=a.width*a.height+b.width*b.height-w*h;
        return std::isfinite(area) && area>0 ? w*h/area : 0;
    }
    static bool nearBox(const HiFaceSearchCameraFaceV1& a, const HiFaceSearchCameraFaceV1& b) {
        if (overlap(a,b)<.5f) return false;
        const float wr=a.width/b.width, hr=a.height/b.height;
        const float dx=(a.x+a.width/2-b.x-b.width/2)/std::min(a.width,b.width);
        const float dy=(a.y+a.height/2-b.y-b.height/2)/std::min(a.height,b.height);
        return wr>=.7f && wr<=1.4f && hr>=.7f && hr<=1.4f && dx*dx+dy*dy<=.09f;
    }
    static bool crowded(const std::vector<HiFaceSearchCameraFaceV1>& faces, size_t index) {
        for (size_t i=0;i<faces.size();++i) if (i!=index && overlap(faces[i],faces[index])>.25f) return true;
        return false;
    }
    static Entry neutral(const HiFaceSearchCameraFaceV1& box) {
        Entry entry; entry.sample.searching=true;
        auto face=box; face.has_similarity=face.threshold_passed=0; face.similarity=0;
        std::fill(std::begin(face.face_id),std::end(face.face_id),'\0');
        entry.sample.faces={face}; return entry;
    }
public:
    void clear() { entries_.clear();bounds_.clear();key_=last_at_=-1;width_=height_=0; }
    bool matches(int64_t key) const { return key_==key; }
    bool expire(int64_t now) {
        bool changed=false;
        for(size_t i=0;i<entries_.size();++i) if(entries_[i].deadline && (now>=entries_[i].deadline || now<last_at_)) {
            entries_[i]=neutral(bounds_[i]);changed=true;
        }
        return changed;
    }
    void observe(const Update& update, int64_t key, int64_t now, int width, int height) {
        expire(now);
        if(key==key_)return; // Duplicate snapshots/timer refreshes never extend a score's lifetime.
        if(key<key_ || now<last_at_)clear();
        const bool continuous=last_at_>=0 && now-last_at_<=300 && width==width_ && height==height_;
        std::vector<Entry> next;
        for(size_t i=0;i<update.faces.size();++i) {
            const auto& face=update.faces[i];auto entry=neutral(face);
            if(face.has_similarity || update.end_reason==HIFACE_SEARCH_END_SPOOF_DETECTED) {
                if (update.end_reason != HIFACE_SEARCH_END_SPOOF_DETECTED) {
                    entry.sample.faces={face};entry.sample.matched=update.matched;
                }
                entry.sample.end_reason=update.end_reason;entry.sample.search_progress=update.search_progress;
                entry.sample.has_liveness=update.has_liveness;entry.sample.liveness_score=update.liveness_score;
                entry.deadline=now+1000;
            } else if(continuous && !crowded(update.faces,i) && update.end_reason==HIFACE_SEARCH_END_NONE) {
                int match=-1;
                for(size_t j=0;j<bounds_.size();++j) if(nearBox(face,bounds_[j])) {
                    if(match>=0){match=-1;break;}match=static_cast<int>(j);
                }
                if(match>=0 && !crowded(bounds_,static_cast<size_t>(match))) {
                    size_t candidates=0;
                    for(const auto& current:update.faces)if(nearBox(current,bounds_[static_cast<size_t>(match)]))++candidates;
                    if(candidates==1 && entries_[static_cast<size_t>(match)].deadline>now) {
                        entry=entries_[static_cast<size_t>(match)];
                        auto& displayed=entry.sample.faces[0];
                        displayed.x=face.x;displayed.y=face.y;displayed.width=face.width;displayed.height=face.height;
                    }
                }
            }
            next.push_back(std::move(entry));
        }
        entries_=std::move(next);bounds_=update.faces;key_=key;last_at_=now;width_=width;height_=height;
    }
    const Update* sample(size_t index) const { return index<entries_.size()?&entries_[index].sample:nullptr; }
    std::string caption(bool include_liveness, bool chinese) const {
        const Update* best=nullptr;
        for(const auto& entry:entries_) {
            if(!entry.deadline || entry.sample.faces.empty())continue;
            const auto& face=entry.sample.faces[0];
            if (entry.sample.end_reason == HIFACE_SEARCH_END_SPOOF_DETECTED)
                return bestSearchScoreCaption(entry.sample,include_liveness,chinese);
            if(searchFaceAccepted(entry.sample,face) && std::isfinite(face.similarity) &&
                (!best || face.similarity>best->faces[0].similarity))best=&entry.sample;
        }
        if(best)return bestSearchMatchCaption(*best,include_liveness);
        for(const auto& entry:entries_) {
            if(!entry.deadline || entry.sample.faces.empty())continue;
            const auto& face=entry.sample.faces[0];
            if(face.has_similarity && std::isfinite(face.similarity) &&
                (!best || face.similarity>best->faces[0].similarity))best=&entry.sample;
        }
        return best?bestSearchScoreCaption(*best,include_liveness,chinese):"";
    }
    std::string captions(bool multiple, bool include_liveness, bool chinese) const {
        if(!multiple)return caption(include_liveness,chinese);
        std::string result;
        for(size_t i=0;i<entries_.size();++i){
            const auto& entry=entries_[i];
            if(!entry.deadline||entry.sample.faces.empty())continue;
            const auto value=bestSearchScoreCaption(entry.sample,false,chinese);
            if(value.empty())continue;
            if(!result.empty())result+="\r\n";
            result+=uiText(u8"人脸 ")+std::to_string(i+1)+": "+value;
        }
        return result;
    }
};
}
