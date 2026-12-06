    STDMETHODIMP GetItem(REFGUID guidKey, PROPVARIANT* item) override { return attrs_->GetItem(guidKey, item); }
    STDMETHODIMP GetItemType(REFGUID guidKey, MF_ATTRIBUTE_TYPE* pType) override { return attrs_->GetItemType(guidKey, pType); }
    STDMETHODIMP CompareItem(REFGUID guidKey, REFPROPVARIANT Value, BOOL* pbResult) override { return attrs_->CompareItem(guidKey, Value, pbResult); }
    STDMETHODIMP Compare(IMFAttributes* pTheirs, MF_ATTRIBUTES_MATCH_TYPE MatchType, BOOL* pbResult) override { return attrs_->Compare(pTheirs, MatchType, pbResult); }
    STDMETHODIMP GetUINT32(REFGUID guidKey, UINT32* punValue) override { return attrs_->GetUINT32(guidKey, punValue); }
    STDMETHODIMP GetUINT64(REFGUID guidKey, UINT64* punValue) override { return attrs_->GetUINT64(guidKey, punValue); }
    STDMETHODIMP GetDouble(REFGUID guidKey, double* pfValue) override { return attrs_->GetDouble(guidKey, pfValue); }
    STDMETHODIMP GetGUID(REFGUID guidKey, GUID* pguidValue) override { return attrs_->GetGUID(guidKey, pguidValue); }
    STDMETHODIMP GetStringLength(REFGUID guidKey, UINT32* pcchLength) override { return attrs_->GetStringLength(guidKey, pcchLength); }
    STDMETHODIMP GetString(REFGUID guidKey, LPWSTR pwszValue, UINT32 cchBufSize, UINT32* pcchLength) override { return attrs_->GetString(guidKey, pwszValue, cchBufSize, pcchLength); }
    STDMETHODIMP GetAllocatedString(REFGUID guidKey, LPWSTR* ppwszValue, UINT32* pcchLength) override { return attrs_->GetAllocatedString(guidKey, ppwszValue, pcchLength); }
    STDMETHODIMP GetBlobSize(REFGUID guidKey, UINT32* pcbBlobSize) override { return attrs_->GetBlobSize(guidKey, pcbBlobSize); }
    STDMETHODIMP GetBlob(REFGUID guidKey, UINT8* pBuf, UINT32 cbBufSize, UINT32* pcbBlobSize) override { return attrs_->GetBlob(guidKey, pBuf, cbBufSize, pcbBlobSize); }
    STDMETHODIMP GetAllocatedBlob(REFGUID guidKey, UINT8** ppBuf, UINT32* pcbSize) override { return attrs_->GetAllocatedBlob(guidKey, ppBuf, pcbSize); }
    STDMETHODIMP GetUnknown(REFGUID guidKey, REFIID riid, LPVOID* ppv) override { return attrs_->GetUnknown(guidKey, riid, ppv); }
    STDMETHODIMP SetItem(REFGUID guidKey, REFPROPVARIANT item) override { return attrs_->SetItem(guidKey, item); }
    STDMETHODIMP DeleteItem(REFGUID guidKey) override { return attrs_->DeleteItem(guidKey); }
    STDMETHODIMP DeleteAllItems() override { return attrs_->DeleteAllItems(); }
    STDMETHODIMP SetUINT32(REFGUID guidKey, UINT32 item) override { return attrs_->SetUINT32(guidKey, item); }
    STDMETHODIMP SetUINT64(REFGUID guidKey, UINT64 item) override { return attrs_->SetUINT64(guidKey, item); }
    STDMETHODIMP SetDouble(REFGUID guidKey, double item) override { return attrs_->SetDouble(guidKey, item); }
    STDMETHODIMP SetGUID(REFGUID guidKey, REFGUID item) override { return attrs_->SetGUID(guidKey, item); }
    STDMETHODIMP SetString(REFGUID guidKey, LPCWSTR item) override { return attrs_->SetString(guidKey, item); }
    STDMETHODIMP SetBlob(REFGUID guidKey, const UINT8* pBuf, UINT32 cbBufSize) override { return attrs_->SetBlob(guidKey, pBuf, cbBufSize); }
    STDMETHODIMP SetUnknown(REFGUID guidKey, IUnknown* item) override { return attrs_->SetUnknown(guidKey, item); }
    STDMETHODIMP LockStore() override { return attrs_->LockStore(); }
    STDMETHODIMP UnlockStore() override { return attrs_->UnlockStore(); }
    STDMETHODIMP GetCount(UINT32* pcItems) override { return attrs_->GetCount(pcItems); }
    STDMETHODIMP GetItemByIndex(UINT32 unIndex, GUID* pguidKey, PROPVARIANT* pValue) override { return attrs_->GetItemByIndex(unIndex, pguidKey, pValue); }
    STDMETHODIMP CopyAllItems(IMFAttributes* pDest) override { return attrs_->CopyAllItems(pDest); }