#pragma once
#include "ui_api.hpp"
#include <baizhi/session.hpp>
#include <algorithm>
#include <utility>

namespace baizhi::tsf {

// A TSF host owns the presentation, never the edit buffer. Read candidates
// lazily on the composing apartment, including pages not painted by our popup.
// Disconnect before EndUIElement so even a retained interface cannot affect
// the next field, keep the service alive or expose the previous candidates.
class CandidateElement final : public ITfCandidateListUIElementBehavior, private Object {
public:
    enum Request { select, finalize, abort, visibility };
    using Callback=HRESULT(*)(void*,Request,UINT);
private:
    // TF_CLUIE_DOCUMENTMGR, COUNT, SELECTION, STRING, PAGEINDEX, CURRENTPAGE.
    enum : DWORD { document=1, count=2, selection=4, strings=8, pages=16, page=32,
                   all=document|count|selection|strings|pages|page };
    const DWORD thread_=GetCurrentThreadId();
    const Session* session_;
    ITfContext* context_;
    void* owner_;
    Callback callback_;
    bool show_=false,visible_=false;
    DWORD flags_=all;
    unsigned revision_,selected_;
    std::vector<UINT> starts_;

    HRESULT connected() const {
        if (GetCurrentThreadId()!=thread_) return RPC_E_WRONG_THREAD;
        return owner_ ? S_OK : TF_E_DISCONNECTED;
    }
    UINT step() const {return session_->emoji() ? View::emojiSlots : View::columns;}
    UINT pageCount() const {
        return starts_.empty() ? UINT(session_->view().pageCount) : UINT(starts_.size());
    }
    UINT start(UINT n) const {return starts_.empty() ? n*step() : starts_[n];}
    UINT current(UINT selected) const {
        if (starts_.empty()) return selected/step();
        return UINT(std::upper_bound(starts_.begin(),starts_.end(),selected)-starts_.begin()-1);
    }
    HRESULT invoke(Request request,UINT value=0) {
        if (auto hr=connected(); FAILED(hr)) return hr;
        // Finalize/Abort can synchronously close and release the element.
        ComPtr<ITfUIElement> keep(this);
        return callback_(owner_,request,value);
    }
public:
    CandidateElement(const Session& session,ITfContext* context,void* owner,Callback callback)
        :session_(&session),context_(context),owner_(owner),callback_(callback),
         revision_(session.candidateRevision()),selected_(session.candidateIndex()) {}

    void disconnect() {
        owner_=nullptr;
        context_=nullptr;
        session_=nullptr;
        show_=visible_=false;
        starts_.clear();
    }
    bool showPopup() const {return show_;}
    void allowPopup(BOOL show) {show_=show!=FALSE;}
    void displayed(bool visible) {visible_=visible;}
    bool changed(bool first=false) {
        const auto selected=session_->candidateIndex();
        flags_=first ? all : 0;
        if (session_->candidateRevision()!=revision_) {
            revision_=session_->candidateRevision();
            starts_.clear();
            flags_|=count|selection|strings|pages|page;
        } else if (selected_!=selected) {
            if (current(selected_)!=current(selected)) flags_|=page;
            flags_|=selection;
        }
        selected_=selected;
        return flags_!=0;
    }
    // Games may fit a different number of candidates on each line. Respect
    // their page map for page navigation and page-local number shortcuts.
    bool mapKey(UINT key,UINT& index,bool& confirm) const {
        if (show_ || starts_.empty() || session_->view().arithmetic) return false;
        const auto n=current(session_->candidateIndex());
        confirm=false;
        if (key==VK_NEXT || key==VK_OEM_PLUS) {
            index=n+1<pageCount() ? start(n+1) : session_->candidateIndex();
        } else if (key==VK_PRIOR || key==VK_OEM_MINUS) {
            index=n ? start(n-1) : session_->candidateIndex();
        } else if (key>='1' && key<='9') {
            const auto end=n+1<pageCount() ? start(n+1) : session_->candidateCount();
            index=start(n)+(key-'1');
            confirm=index<end;
            if (!confirm) index=session_->candidateIndex();
        } else return false;
        return true;
    }

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid,void** out) override {
        if (!out) return E_POINTER;
        *out=nullptr;
        if (iid!=IID_IUnknown && iid!=__uuidof(ITfUIElement) &&
            iid!=candidate_list && iid!=candidate_behavior) return E_NOINTERFACE;
        *out=static_cast<ITfCandidateListUIElementBehavior*>(this);
        AddRef();
        return S_OK;
    }
    ULONG STDMETHODCALLTYPE AddRef() override {return retain();}
    ULONG STDMETHODCALLTYPE Release() override {return release(this);}
    HRESULT STDMETHODCALLTYPE GetDescription(BSTR* description) override {
        if (!description) return E_POINTER;
        *description=SysAllocString(L"白纸输入法候选");
        return *description ? S_OK : E_OUTOFMEMORY;
    }
    HRESULT STDMETHODCALLTYPE GetGUID(GUID* guid) override {
        if (!guid) return E_POINTER;
        // Identifies this TIP's candidate UI, independent of its COM class.
        *guid={0x5178f8db,0x2e0e,0x4757,{0x8c,0x9d,0xa2,0x8f,0x65,0x18,0xa5,0xf6}};
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE Show(BOOL show) override {
        if (auto hr=connected(); FAILED(hr)) return hr;
        if (show_==(show!=FALSE)) return S_OK;
        show_=show!=FALSE;
        if (show_) starts_.clear();
        return invoke(visibility);
    }
    HRESULT STDMETHODCALLTYPE IsShown(BOOL* shown) override {
        if (!shown) return E_POINTER;
        if (GetCurrentThreadId()!=thread_) return RPC_E_WRONG_THREAD;
        *shown=visible_;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetUpdatedFlags(DWORD* flags) override {
        if (!flags) return E_POINTER;
        *flags=0;
        if (auto hr=connected(); FAILED(hr)) return hr;
        *flags=flags_;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetDocumentMgr(ITfDocumentMgr** doc) override {
        if (!doc) return E_POINTER;
        *doc=nullptr;
        if (auto hr=connected(); FAILED(hr)) return hr;
        return context_->GetDocumentMgr(doc);
    }
    HRESULT STDMETHODCALLTYPE GetCount(UINT* result) override {
        if (!result) return E_POINTER;
        *result=0;
        if (auto hr=connected(); FAILED(hr)) return hr;
        *result=session_->candidateCount();
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetSelection(UINT* index) override {
        if (!index) return E_POINTER;
        *index=0;
        if (auto hr=connected(); FAILED(hr)) return hr;
        if (!session_->candidateCount()) return S_FALSE;
        *index=session_->candidateIndex();
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetString(UINT index,BSTR* value) override try {
        if (!value) return E_POINTER;
        *value=nullptr;
        if (auto hr=connected(); FAILED(hr)) return hr;
        if (index>=session_->candidateCount()) return E_INVALIDARG;
        const auto word=session_->candidateText(index);
        *value=SysAllocStringLen(word.data(),UINT(word.size()));
        return *value ? S_OK : E_OUTOFMEMORY;
    } catch (...) {return E_OUTOFMEMORY;}
    HRESULT STDMETHODCALLTYPE GetPageIndex(UINT* indices,UINT size,UINT* countOut) override {
        if (!countOut) return E_POINTER;
        *countOut=0;
        if (auto hr=connected(); FAILED(hr)) return hr;
        *countOut=pageCount();
        if (!indices) return S_OK;
        for (UINT i=0;i<std::min(size,*countOut);++i) indices[i]=start(i);
        return size<*countOut ? S_FALSE : S_OK;
    }
    HRESULT STDMETHODCALLTYPE SetPageIndex(UINT* indices,UINT size) override try {
        if (auto hr=connected(); FAILED(hr)) return hr;
        if (!size) {starts_.clear();return S_OK;}
        if (!indices || size>session_->candidateCount() || indices[0]!=0) return E_INVALIDARG;
        for (UINT i=1;i<size;++i)
            if (indices[i]<=indices[i-1] || indices[i]>=session_->candidateCount()) return E_INVALIDARG;
        if (show_) return S_FALSE;
        starts_.assign(indices,indices+size);
        return S_OK;
    } catch (...) {return E_OUTOFMEMORY;}
    HRESULT STDMETHODCALLTYPE GetCurrentPage(UINT* result) override {
        if (!result) return E_POINTER;
        *result=0;
        if (auto hr=connected(); FAILED(hr)) return hr;
        if (!pageCount()) return S_FALSE;
        *result=current(session_->candidateIndex());
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE SetSelection(UINT index) override {
        if (auto hr=connected(); FAILED(hr)) return hr;
        if (index>=session_->candidateCount()) return E_INVALIDARG;
        if (index==session_->candidateIndex()) return S_OK;
        return invoke(select,index);
    }
    HRESULT STDMETHODCALLTYPE Finalize() override {
        if (auto hr=connected(); FAILED(hr)) return hr;
        return session_->candidateCount() ? invoke(finalize,session_->candidateIndex()) : S_FALSE;
    }
    HRESULT STDMETHODCALLTYPE Abort() override {return invoke(abort);}
};
} // namespace baizhi::tsf
