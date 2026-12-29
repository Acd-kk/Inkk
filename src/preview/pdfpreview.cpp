#include "filepreview.h"
#include <QDir>
#include <QElapsedTimer>
#include <QThread>
#include <QScopeGuard>
#include <cmath>

#ifdef Q_OS_WIN
#include <qt_windows.h>
#include <roapi.h>
#include <asyncinfo.h>
#include <shcore.h>
#include <wrl/client.h>
#include <winstring.h>
#elif defined(INKK_PDF_PREVIEW)
#include <QFile>
#include <QPdfDocument>
#endif

namespace inkk {
#ifdef Q_OS_WIN
// COM implements these interfaces outside this translation unit. External
// linkage keeps the compiler from treating their pure virtual calls as unreachable.
namespace pdfabi {
using Microsoft::WRL::ComPtr;

// MinGW has Windows.Foundation and the stream adapters, but no Data.Pdf
// header. These are the ABI prefixes used here, in WinRT metadata order.
// https://learn.microsoft.com/uwp/api/windows.data.pdf.pdfdocument
// https://github.com/microsoft/windows-rs/blob/master/crates/libs/windows/src/Windows/Data/Pdf/mod.rs
constexpr GUID randomStreamId{0x905a0fe1,0xbc53,0x11df,{0x8c,0x49,0x00,0x1e,0x4f,0xc6,0x86,0xda}};
constexpr GUID pdfFactoryId{0x433a0b5f,0xc007,0x4788,{0x90,0xf2,0x08,0x14,0x3d,0x92,0x25,0x99}};
constexpr GUID renderOptionsId{0x3c98056f,0xb7cf,0x4c29,{0x9a,0x04,0x52,0xd9,0x02,0x67,0xf4,0x25}};
struct PageSize { float width,height; };
struct PageRect { float x,y,width,height; };
struct Options : IInspectable {
    virtual HRESULT STDMETHODCALLTYPE get_SourceRect(PageRect *)=0;
    virtual HRESULT STDMETHODCALLTYPE put_SourceRect(PageRect)=0;
    virtual HRESULT STDMETHODCALLTYPE get_DestinationWidth(UINT32 *)=0;
    virtual HRESULT STDMETHODCALLTYPE put_DestinationWidth(UINT32)=0;
    virtual HRESULT STDMETHODCALLTYPE get_DestinationHeight(UINT32 *)=0;
    virtual HRESULT STDMETHODCALLTYPE put_DestinationHeight(UINT32)=0;
};
struct AsyncResult : IInspectable {
    virtual HRESULT STDMETHODCALLTYPE put_Completed(IUnknown *)=0;
    virtual HRESULT STDMETHODCALLTYPE get_Completed(IUnknown **)=0;
};
struct PageResult : AsyncResult {
    virtual HRESULT STDMETHODCALLTYPE GetResults()=0;
};
struct Page : IInspectable {
    virtual HRESULT STDMETHODCALLTYPE RenderToStreamAsync(IUnknown *,PageResult **)=0;
    virtual HRESULT STDMETHODCALLTYPE RenderWithOptionsToStreamAsync(IUnknown *,Options *,PageResult **)=0;
    virtual HRESULT STDMETHODCALLTYPE PreparePageAsync(PageResult **)=0;
    virtual HRESULT STDMETHODCALLTYPE get_Index(UINT32 *)=0;
    virtual HRESULT STDMETHODCALLTYPE get_Size(PageSize *)=0;
};
struct Pdf : IInspectable {
    virtual HRESULT STDMETHODCALLTYPE GetPage(UINT32,Page **)=0;
    virtual HRESULT STDMETHODCALLTYPE get_PageCount(UINT32 *)=0;
};
struct DocumentResult : AsyncResult {
    virtual HRESULT STDMETHODCALLTYPE GetResults(Pdf **)=0;
};
struct PdfFactory : IInspectable {
    virtual HRESULT STDMETHODCALLTYPE LoadFromFileAsync(IUnknown *,DocumentResult **)=0;
    virtual HRESULT STDMETHODCALLTYPE LoadFromFileWithPasswordAsync(IUnknown *,HSTRING,DocumentResult **)=0;
    virtual HRESULT STDMETHODCALLTYPE LoadFromStreamAsync(IUnknown *,DocumentResult **)=0;
};

bool complete(IUnknown *operation)
{
    ComPtr<IAsyncInfo> info;
    if (!operation || FAILED(operation->QueryInterface(IID_PPV_ARGS(info.GetAddressOf())))) return false;
    QElapsedTimer timer;
    timer.start();
    AsyncStatus status{};
    while (SUCCEEDED(info->get_Status(&status))) {
        if (status!=AsyncStatus::Started) return status==AsyncStatus::Completed;
        if (timer.elapsed()>12000) {info->Cancel(); return false;}
        QThread::msleep(5);
    }
    return false;
}

bool render(const QString &path,int requested,FilePreview &result)
{
    if (FAILED(RoInitialize(RO_INIT_MULTITHREADED))) return false;
    auto shutdown=qScopeGuard([]{ RoUninitialize(); });
    HSTRING type=nullptr,optionsType=nullptr;
    auto strings=qScopeGuard([&] { WindowsDeleteString(type); WindowsDeleteString(optionsType); });
    const wchar_t factoryName[]=L"Windows.Data.Pdf.PdfDocument";
    const wchar_t optionsName[]=L"Windows.Data.Pdf.PdfPageRenderOptions";
    if (FAILED(WindowsCreateString(factoryName,std::size(factoryName)-1,&type)) ||
        FAILED(WindowsCreateString(optionsName,std::size(optionsName)-1,&optionsType))) return false;
    ComPtr<PdfFactory> factory;
    ComPtr<IUnknown> input;
    const auto native=QDir::toNativeSeparators(path).toStdWString();
    if (FAILED(RoGetActivationFactory(type,pdfFactoryId,reinterpret_cast<void **>(factory.GetAddressOf()))) ||
        FAILED(CreateRandomAccessStreamOnFile(native.c_str(),STGM_READ|STGM_SHARE_DENY_NONE,
                randomStreamId,reinterpret_cast<void **>(input.GetAddressOf())))) return false;
    ComPtr<DocumentResult> opening;
    ComPtr<Pdf> pdf;
    UINT32 pages=0;
    if (FAILED(factory->LoadFromStreamAsync(input.Get(),opening.GetAddressOf())) || !complete(opening.Get()) ||
        FAILED(opening->GetResults(pdf.GetAddressOf())) || !pdf || FAILED(pdf->get_PageCount(&pages)) ||
        pages==0 || pages>1000000) return false;
    result.pages=int(pages);
    result.pageNumber=qBound(0,requested,int(pages)-1);
    ComPtr<Page> page;
    PageSize size{};
    if (FAILED(pdf->GetPage(result.pageNumber,page.GetAddressOf())) || !page ||
        FAILED(page->get_Size(&size)) || !std::isfinite(size.width) || !std::isfinite(size.height) ||
        size.width<1 || size.height<1) return false;
    const double scale=std::min(1800./size.width,2500./size.height);
    ComPtr<IInspectable> instance;
    ComPtr<Options> opts;
    if (FAILED(RoActivateInstance(optionsType,instance.GetAddressOf())) ||
        FAILED(instance->QueryInterface(renderOptionsId,reinterpret_cast<void **>(opts.GetAddressOf()))) ||
        FAILED(opts->put_DestinationWidth(qMax(1,qRound(size.width*scale)))) ||
        FAILED(opts->put_DestinationHeight(qMax(1,qRound(size.height*scale))))) return false;
    ComPtr<IStream> memory;
    ComPtr<IUnknown> output;
    ComPtr<PageResult> painting;
    if (FAILED(CreateStreamOnHGlobal(nullptr,TRUE,memory.GetAddressOf())) ||
        FAILED(CreateRandomAccessStreamOverStream(memory.Get(),BSOS_DEFAULT,randomStreamId,
                                               reinterpret_cast<void **>(output.GetAddressOf()))) ||
        FAILED(page->RenderWithOptionsToStreamAsync(output.Get(),opts.Get(),painting.GetAddressOf())) ||
        !complete(painting.Get()) || FAILED(painting->GetResults())) return false;
    STATSTG stat{};
    if (FAILED(memory->Stat(&stat,STATFLAG_NONAME)) || !stat.cbSize.QuadPart ||
        stat.cbSize.QuadPart>32*1024*1024 || FAILED(memory->Seek({},STREAM_SEEK_SET,nullptr))) return false;
    QByteArray png(qsizetype(stat.cbSize.QuadPart),Qt::Uninitialized);
    ULONG read=0;
    if (FAILED(memory->Read(png.data(),ULONG(png.size()),&read)) || read!=png.size()) return false;
    return result.page.loadFromData(png);
}
} // namespace pdfabi
#endif

FilePreview loadPdfPage(const QString &path,int page)
{
    FilePreview result;
    result.kind=PreviewKind::Pdf;
#ifdef Q_OS_WIN
    if (pdfabi::render(path,page,result)) return result;
#elif defined(INKK_PDF_PREVIEW)
    // Qt PDF 6.4 retains loader allocations for truncated files. Check the
    // trailer on the same open device before handing a partial download to it.
    QFile input(path);
    QPdfDocument pdf(nullptr);
    constexpr qint64 trailerLimit=64*1024;
    if (input.open(QIODevice::ReadOnly) && input.seek(qMax<qint64>(0,input.size()-trailerLimit))
        && input.read(trailerLimit).contains("%%EOF") && input.seek(0))
        pdf.load(&input);
    if (pdf.status()==QPdfDocument::Status::Ready && pdf.pageCount()>0 && pdf.pageCount()<=1000000) {
        const int index=qBound(0,page,pdf.pageCount()-1);
        const auto size=pdf.pagePointSize(index);
        if (std::isfinite(size.width()) && std::isfinite(size.height()) &&
            size.width()>=1 && size.height()>=1) {
            const auto target=size.scaled(1800,2500,Qt::KeepAspectRatio).toSize().expandedTo({1,1});
            result.page=pdf.render(index,target);
            if (!result.page.isNull()) {
                result.pages=pdf.pageCount();
                result.pageNumber=index;
                return result;
            }
        }
    }
#else
    Q_UNUSED(path)
    Q_UNUSED(page)
#endif
    result.message=QObject::tr("无法预览此 PDF，请用系统应用打开。");
    return result;
}
} // namespace inkk
