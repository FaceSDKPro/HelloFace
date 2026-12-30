#pragma once
#include "demo_service.h"
#include "ui_language.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <utility>

namespace hiface_demo {
// A timeout can select an already processed frame. Keep its scores and JPEG off the live overlay.
inline int64_t searchOverlayTimestamp(const Update& result, uint64_t previous_frame_id, int64_t captured_ms) {
    if (result.end_reason == HIFACE_SEARCH_END_TIMEOUT && result.frame_id <= previous_frame_id) return -1;
    return captured_ms;
}

// UI-only score retention, matching Android's 1s display and unambiguous <=300ms associations.
// Always draw current coordinates. These copies never return to SDK decisions or database writes.
class SearchOverlay {
    struct Entry { Update sample; int64_t deadline = 0; };
    std::vector<Entry> entries_, next_;
    std::vector<HiFaceSearchCameraFaceV1> bounds_;
    bool changed_ = false;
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
    static void neutral(Entry& entry, const HiFaceSearchCameraFaceV1& box) {
        auto& sample=entry.sample;
        entry.deadline=0;
        sample.searching=true;sample.matched=sample.has_liveness=false;
        sample.liveness_score=0;sample.end_reason=sample.search_progress=0;
        sample.faces.assign(1,box);
        auto& face=sample.faces[0]; face.has_similarity=face.threshold_passed=0; face.similarity=0;
        std::fill(std::begin(face.face_id),std::end(face.face_id),'\0');
    }
    // Moving a box or renewing a deadline does not change the displayed text.
    static bool sameResult(const Update& a, const Update& b) {
        const auto& x=a.faces[0];const auto& y=b.faces[0];
        return a.matched==b.matched && a.end_reason==b.end_reason &&
            a.has_liveness==b.has_liveness && (!a.has_liveness || a.liveness_score==b.liveness_score) &&
            x.has_similarity==y.has_similarity && x.threshold_passed==y.threshold_passed &&
            x.similarity==y.similarity && std::strncmp(x.face_id,y.face_id,sizeof(x.face_id))==0;
    }
public:
    void clear(int64_t discarded_key=-1) {
        changed_ |= !entries_.empty();
        entries_.clear();next_.clear();bounds_.clear();key_=discarded_key;last_at_=-1;width_=height_=0;
    }
    bool takeChanges() { return std::exchange(changed_,false); }
    bool matches(int64_t key) const { return key_==key; }
    bool expire(int64_t now) {
        bool changed=false;
        for(size_t i=0;i<entries_.size();++i) if(entries_[i].deadline && (now>=entries_[i].deadline || now<last_at_)) {
            neutral(entries_[i],bounds_[i]);changed=true;
        }
        changed_ |= changed;
        return changed;
    }
    void observe(const Update& update, int64_t key, int64_t now, int width, int height) {
        expire(now);
        if(key<=key_)return; // Replayed snapshots never renew or restore a score.
        if(!update.searching || update.paused || update.search_progress==HIFACE_SEARCH_STAGE_EMPTY_GALLERY ||
           update.end_reason==HIFACE_SEARCH_END_NO_FACE || update.faces.empty()) {
            clear(key);return;
        }
        // A selected primary face can switch people while the other detections are hidden.
        const bool all_visible=update.detected_count<=update.faces.size();
        const bool continuous=all_visible && last_at_>=0 && key-key_<=300 && now>=last_at_ &&
            now-last_at_<=300 && width==width_ && height==height_;
        changed_ |= entries_.size()!=update.faces.size();
        next_.resize(update.faces.size());
        for(size_t i=0;i<update.faces.size();++i) {
            const auto& face=update.faces[i];auto& entry=next_[i];
            neutral(entry,face);
            if(face.has_similarity || update.end_reason==HIFACE_SEARCH_END_SPOOF_DETECTED) {
                if (update.end_reason != HIFACE_SEARCH_END_SPOOF_DETECTED) {
                    entry.sample.faces[0]=face;entry.sample.matched=update.matched;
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
            if(!changed_ && !sameResult(entries_[i].sample,entry.sample))changed_=true;
        }
        entries_.swap(next_);bounds_=update.faces;key_=key;last_at_=all_visible?now:-1;width_=width;height_=height;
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
