// RARLAB UnRAR adapter; WFM additions are LGPL-2.1-or-later.
// UnRAR source code may be used in any software to handle
// RAR archives without limitations free of charge, but cannot be
// used to develop RAR (WinRAR) compatible archiver and to
// re-create RAR compression algorithm, which is proprietary.
// Distribution of modified UnRAR source code in separate form
// or as a part of other software is permitted, provided that
// full text of this paragraph, starting from "UnRAR source code"
// words, is included in license, or in documentation if license
// is not available, and in source code comments of resulting package.

#include "WfmUnrar.h"
#include "../../../Windows/PropVariant.h"
#include "../../../Common/StringConvert.h"
#include "../../Common/FileStreams.h"
#include "../../IPassword.h"
#include <errno.h>
#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include <wchar.h>
#include <unistd.h>
#include <vector>

#define _UNIX
#include "dll.hpp"
// The DLL's Win32 compatibility macros must not change 7-Zip's COM types.
#undef LONG
#undef HANDLE
#undef LPARAM
#undef UINT

// Upstream's ErrHandler is global. Serialize native sessions, while keeping
// UnRAR's own RAR5 decode/hash workers enabled within each session.
static pthread_mutex_t g_unrarMutex = PTHREAD_MUTEX_INITIALIZER;

class UnrarSession
{
  bool _locked;
public:
  void *Handle;
  UnrarSession(): _locked(false), Handle(NULL) {}
  ~UnrarSession()
  {
    if (Handle) RARCloseArchive(Handle);
    if (_locked) pthread_mutex_unlock(&g_unrarMutex);
  }
  bool Lock(const WfmEngineCallbacks *callbacks)
  {
    for (;;)
    {
      if (callbacks && callbacks->isCanceled &&
          callbacks->isCanceled(callbacks->context)) return false;
      const int error = pthread_mutex_trylock(&g_unrarMutex);
      if (!error) { _locked = true; return true; }
      if (error != EBUSY) return false;
      usleep(10000);
    }
  }
};

struct UnrarItem
{
  UString Path;
  UInt64 Size;
  unsigned Flags, HostOS, Mode, Redir;
  FILETIME MTime;
};

class WfmUnrarArchive Z7_final: public IInArchive, public CMyUnknownImp
{
  Z7_COM_UNKNOWN_IMP_1(IInArchive)
  Z7_IFACE_COM7_IMP(IInArchive)
  UString _source;
  const WfmEngineCallbacks *_callbacks;
  CMyComPtr<IArchiveOpenCallback> _openCallback;
  IArchiveExtractCallback *_extractCallback; // Borrowed during Extract only.
  CMyComPtr<ISequentialOutStream> _output;
  CObjectVector<UnrarItem> _items;
  std::vector<wchar_t> _nameBuffer;
  HRESULT _callbackResult;
  bool _passwordAsked;
  UInt64 _completed, _total;

  bool Canceled() const
  {
    return _callbacks && _callbacks->isCanceled &&
        _callbacks->isCanceled(_callbacks->context);
  }
  void ResetCallbacks()
  {
    _callbackResult = S_OK;
    _passwordAsked = false;
  }
  int OnCallback(unsigned msg, long p1, long p2);
  static int NativeCallback(unsigned msg, long user, long p1, long p2)
  {
    WfmUnrarArchive *self = (WfmUnrarArchive *)user;
    try { return self->OnCallback(msg, p1, p2); }
    catch (...) { self->_callbackResult = E_OUTOFMEMORY; return -1; }
  }
  int OpenNative(UnrarSession &session, unsigned mode)
  {
    RAROpenArchiveDataEx data = {};
    data.ArcNameW = const_cast<wchar_t *>(_source.Ptr());
    data.OpenMode = mode;
    data.Callback = NativeCallback;
    data.UserData = (long)this;
    session.Handle = RAROpenArchiveEx(&data);
    return session.Handle ? ERAR_SUCCESS : (int)data.OpenResult;
  }
  int ReadItem(void *handle, UnrarItem &item)
  {
    // Use the extended name field, not the legacy 1024-character truncation.
    if (_nameBuffer.empty()) _nameBuffer.resize(65536);
    RARHeaderDataEx header = {};
    header.FileNameEx = _nameBuffer.data();
    header.FileNameExSize = (unsigned)_nameBuffer.size();
    const int result = RARReadHeaderEx(handle, &header);
    if (result != ERAR_SUCCESS) return result;
    item.Path = _nameBuffer.data();
    item.Size = ((UInt64)header.UnpSizeHigh << 32) | header.UnpSize;
    item.Flags = header.Flags;
    item.HostOS = header.HostOS;
    item.Mode = header.FileAttr;
    item.Redir = header.RedirType;
    item.MTime.dwLowDateTime = header.MtimeLow;
    item.MTime.dwHighDateTime = header.MtimeHigh;
    return ERAR_SUCCESS;
  }
public:
  WfmUnrarArchive(const UString &source, const WfmEngineCallbacks *callbacks):
      _source(source), _callbacks(callbacks), _extractCallback(NULL),
      _callbackResult(S_OK),
      _passwordAsked(false), _completed(0), _total(0) {}
};

int WfmUnrarArchive::OnCallback(unsigned msg, long p1, long p2)
{
  if (Canceled()) { _callbackResult = E_ABORT; return -1; }
  if (msg == UCM_NEEDPASSWORDW)
  {
    if (_passwordAsked) { _callbackResult = E_ABORT; return -1; }
    _passwordAsked = true;
    CMyComPtr<ICryptoGetTextPassword> crypto;
    if (_extractCallback)
      _extractCallback->QueryInterface(IID_ICryptoGetTextPassword, (void **)&crypto);
    else if (_openCallback)
      _openCallback->QueryInterface(IID_ICryptoGetTextPassword, (void **)&crypto);
    CMyComBSTR_Wipe password;
    _callbackResult = crypto ? crypto->CryptoGetTextPassword(&password) : E_ABORT;
    if (_callbackResult != S_OK) return -1;
    const size_t length = wcslen(password);
    if (p2 <= 0 || length >= (size_t)p2)
      { _callbackResult = E_ABORT; return -1; }
    memcpy((void *)p1, (const wchar_t *)password, (length + 1) * sizeof(wchar_t));
    return 1;
  }
  if (msg == UCM_NEEDPASSWORD) return -1; // Always use the Unicode callback.
  if (msg == UCM_CHANGEVOLUMEW && p2 == RAR_VOL_ASK)
  {
    // Only accept the automatically named volume beside the original archive.
    // Calling the existing volume callback also records the exact missing name.
    UString path((const wchar_t *)p1);
    const int slash = path.ReverseFind(L'/');
    const int sourceSlash = _source.ReverseFind(L'/');
    UString directory(path), sourceDirectory(_source);
    directory.DeleteFrom((unsigned)(slash + 1));
    sourceDirectory.DeleteFrom((unsigned)(sourceSlash + 1));
    if (directory != sourceDirectory) { _callbackResult = E_FAIL; return -1; }
    CMyComPtr<IArchiveOpenVolumeCallback> volume;
    if (_openCallback)
      _openCallback->QueryInterface(IID_IArchiveOpenVolumeCallback, (void **)&volume);
    CMyComPtr<IInStream> stream;
    _callbackResult = volume ? volume->GetStream(path.Ptr(slash + 1), &stream) : E_FAIL;
    if (_callbackResult == S_OK && stream) return 1;
    // S_FALSE means missing volume here, not "this is not a RAR archive".
    _callbackResult = E_FAIL;
    return -1;
  }
  if (msg == UCM_LARGEDICT) return 0; // Retain UnRAR's default dictionary limit.
  if (msg != UCM_PROCESSDATA) return 1;
  if (p2 < 0 || (UInt64)p2 > UINT64_MAX - _completed)
    { _callbackResult = E_FAIL; return -1; }
  const Byte *bytes = (const Byte *)p1;
  UInt64 remaining = (UInt64)p2;
  while (_output && remaining)
  {
    const UInt32 count = remaining > (UInt32)-1 ? (UInt32)-1 : (UInt32)remaining;
    UInt32 written = 0;
    _callbackResult = _output->Write(bytes, count, &written);
    if (_callbackResult != S_OK || !written || written > count)
    {
      if (_callbackResult == S_OK) _callbackResult = E_FAIL;
      return -1;
    }
    bytes += written;
    remaining -= written;
  }
  _completed += (UInt64)p2;
  if (_extractCallback)
    _callbackResult = _extractCallback->SetCompleted(&_completed);
  return _callbackResult == S_OK ? 1 : -1;
}

Z7_COM7F_IMF(WfmUnrarArchive::Open(IInStream *, const UInt64 *,
    IArchiveOpenCallback *callback))
{
  Close();
  _openCallback = callback;
  ResetCallbacks();
  // Probe without the native-session lock, so ZIP/7z tasks never queue behind
  // a running RAR task. Match UnRAR's 4 MiB SFX signature scan limit.
  CInFileStream file;
  if (!file.Open(us2fs(_source))) return E_FAIL;
  ISequentialInStream *probe = &file;
  // PS5 payload threads have small stacks; keep the signature probe on heap.
  std::vector<Byte> probeBuffer(65536 + 7);
  Byte *buffer = probeBuffer.data();
  unsigned carry = 0;
  bool signature = false;
  for (unsigned block = 0; block < 64 && !signature; ++block)
  {
    if (Canceled()) return E_ABORT;
    UInt32 read = 0;
    RINOK(probe->Read(buffer + carry, 65536, &read))
    const unsigned size = carry + read;
    for (unsigned i = 0; i + 4 <= size; ++i)
      if (!memcmp(buffer + i, "RE~^", 4) ||
          (i + 7 <= size && !memcmp(buffer + i, "Rar!\x1a\x07", 6) &&
           buffer[i + 6] <= 1))
      { signature = true; break; }
    if (!read) break;
    carry = size < 7 ? size : 7;
    memmove(buffer, buffer + size - carry, carry);
  }
  if (!signature) return S_FALSE;
  UnrarSession session;
  if (!session.Lock(_callbacks)) return E_ABORT;
  int error = OpenNative(session, RAR_OM_LIST);
  if (_callbackResult != S_OK) return _callbackResult;
  if (error == ERAR_BAD_ARCHIVE || error == ERAR_UNKNOWN_FORMAT) return S_FALSE;
  if (error != ERAR_SUCCESS) return E_FAIL;
  for (;;)
  {
    if (Canceled()) return E_ABORT;
    UnrarItem item;
    error = ReadItem(session.Handle, item);
    if (error == ERAR_END_ARCHIVE) return S_OK;
    if (_callbackResult != S_OK) return _callbackResult;
    if (error != ERAR_SUCCESS) return E_FAIL;
    _items.Add(item);
    error = RARProcessFile(session.Handle, RAR_SKIP, NULL, NULL);
    if (_callbackResult != S_OK) return _callbackResult;
    if (error != ERAR_SUCCESS) return E_FAIL;
  }
}

Z7_COM7F_IMF(WfmUnrarArchive::Close())
{
  _output.Release();
  _extractCallback = NULL;
  _openCallback.Release();
  _items.Clear();
  return S_OK;
}
Z7_COM7F_IMF(WfmUnrarArchive::GetNumberOfItems(UInt32 *count))
  { *count = _items.Size(); return S_OK; }
Z7_COM7F_IMF(WfmUnrarArchive::GetProperty(UInt32 index, PROPID id, PROPVARIANT *value))
{
  if (index >= _items.Size()) return E_INVALIDARG;
  const UnrarItem &item = _items[index];
  NWindows::NCOM::CPropVariant prop;
  switch (id)
  {
    case kpidPath: prop = item.Path; break;
    case kpidIsDir: prop = (item.Flags & RHDF_DIRECTORY) != 0; break;
    case kpidSize: if (item.Size != UINT64_MAX) prop = item.Size; break;
    case kpidPosixAttrib: if (item.HostOS == 3) prop = (UInt32)item.Mode; break;
    case kpidHardLink: if (item.Redir) prop = L"skipped"; break;
    case kpidMTime:
      if (item.MTime.dwLowDateTime || item.MTime.dwHighDateTime) prop = item.MTime;
      break;
  }
  prop.Detach(value);
  return S_OK;
}

Z7_COM7F_IMF(WfmUnrarArchive::Extract(const UInt32 *indices, UInt32 count,
    Int32 testMode, IArchiveExtractCallback *callback))
{
  // The helper always extracts all members in archive order, including solids.
  if (indices || count != (UInt32)-1 || testMode) return E_NOTIMPL;
  _extractCallback = callback;
  ResetCallbacks();
  _completed = _total = 0;
  FOR_VECTOR (i, _items)
    if (_items[i].Size != UINT64_MAX && _items[i].Size <= UINT64_MAX - _total)
      _total += _items[i].Size;
  RINOK(callback->SetTotal(_total))
  UnrarSession session;
  if (!session.Lock(_callbacks)) return E_ABORT;
  int error = OpenNative(session, RAR_OM_EXTRACT);
  if (_callbackResult != S_OK) return _callbackResult;
  if (error != ERAR_SUCCESS) return E_FAIL;
  for (unsigned i = 0; i < _items.Size(); ++i)
  {
    if (Canceled()) return E_ABORT;
    UnrarItem item;
    error = ReadItem(session.Handle, item);
    if (_callbackResult != S_OK) return _callbackResult;
    if (error != ERAR_SUCCESS) return E_FAIL;
    const UnrarItem &expected = _items[i];
    if (item.Path != expected.Path || item.Size != expected.Size ||
        item.Flags != expected.Flags || item.HostOS != expected.HostOS ||
        item.Mode != expected.Mode || item.Redir != expected.Redir)
      return E_FAIL; // Do not publish data against stale inspection metadata.
    RINOK(callback->GetStream(i, &_output, NArchive::NExtract::NAskMode::kExtract))
    RINOK(callback->PrepareOperation(NArchive::NExtract::NAskMode::kExtract))
    // TEST verifies checksums and emits bytes, but never writes archive paths.
    // SKIP still decodes solid dependencies when needed, without emitting them.
    error = RARProcessFile(session.Handle, item.Redir ? RAR_SKIP : RAR_TEST, NULL, NULL);
    _output.Release();
    if (_callbackResult != S_OK) return _callbackResult;
    const Int32 operation = error == ERAR_SUCCESS ?
        NArchive::NExtract::NOperationResult::kOK :
        NArchive::NExtract::NOperationResult::kDataError;
    RINOK(callback->SetOperationResult(operation))
    if (error != ERAR_SUCCESS) return E_FAIL;
  }
  UnrarItem extra;
  error = ReadItem(session.Handle, extra);
  if (_callbackResult != S_OK) return _callbackResult;
  return error == ERAR_END_ARCHIVE ? S_OK : E_FAIL;
}

Z7_COM7F_IMF(WfmUnrarArchive::GetArchiveProperty(PROPID, PROPVARIANT *value))
{
  NWindows::NCOM::CPropVariant prop;
  prop.Detach(value);
  return S_OK;
}
Z7_COM7F_IMF(WfmUnrarArchive::GetNumberOfProperties(UInt32 *count))
  { *count = 0; return S_OK; }
Z7_COM7F_IMF(WfmUnrarArchive::GetNumberOfArchiveProperties(UInt32 *count))
  { *count = 0; return S_OK; }
Z7_COM7F_IMF(WfmUnrarArchive::GetPropertyInfo(UInt32, BSTR *, PROPID *, VARTYPE *))
  { return E_INVALIDARG; }
Z7_COM7F_IMF(WfmUnrarArchive::GetArchivePropertyInfo(UInt32, BSTR *, PROPID *, VARTYPE *))
  { return E_INVALIDARG; }

IInArchive *WfmCreateUnrarArchive(const UString &source,
    const WfmEngineCallbacks *callbacks)
{
  return new WfmUnrarArchive(source, callbacks);
}
