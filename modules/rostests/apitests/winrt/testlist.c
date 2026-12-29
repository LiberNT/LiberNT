#define STANDALONE
#include <apitest.h>

extern void func_AnalyticsInfo(void);
extern void func_AppInstallManager(void);
extern void func_Calendar(void);
extern void func_CodecQuery(void);
extern void func_CoreApplication(void);
extern void func_DateTimeFormatting(void);
extern void func_DesignMode(void);
extern void func_DispatcherQueue(void);
extern void func_DisplayInformationInterop(void);
extern void func_GraphicsCapture(void);
extern void func_HString(void);
extern void func_HttpClient(void);
extern void func_HttpContentSignature(void);
extern void func_HttpResponseMetadata(void);
extern void func_PropertyValueMarshal(void);
extern void func_Language(void);
extern void func_MediaSessionManager(void);
extern void func_NotificationData(void);
extern void func_NumberFormatting(void);
extern void func_PropertyValueArray(void);
extern void func_PackageManager(void);
extern void func_ParameterizedIid(void);
extern void func_PdfRenderer(void);
extern void func_PenDevice(void);
extern void func_PowerManager(void);
extern void func_RoRegistration(void);
extern void func_SignedPackage(void);
extern void func_ToastCallback(void);
extern void func_ToastHistory(void);
extern void func_ToastHistoryChild(void);
extern void func_ToastNotification(void);
extern void func_ToastShell(void);
extern void func_PropertyValueDouble(void);
extern void func_TypeRefProperties(void);
extern void func_PropertyValueName(void);
extern void func_ValueSet(void);
extern void func_XmlDocument(void);

const struct test winetest_testlist[] =
{
    { "AnalyticsInfo", func_AnalyticsInfo },
    { "AppInstallManager", func_AppInstallManager },
    { "Calendar", func_Calendar },
    { "CodecQuery", func_CodecQuery },
    { "CoreApplication", func_CoreApplication },
    { "DateTimeFormatting", func_DateTimeFormatting },
    { "DesignMode", func_DesignMode },
    { "DispatcherQueue", func_DispatcherQueue },
    { "DisplayInformationInterop", func_DisplayInformationInterop },
    { "GraphicsCapture", func_GraphicsCapture },
    { "HString", func_HString },
    { "HttpClient", func_HttpClient },
    { "HttpContentSignature", func_HttpContentSignature },
    { "HttpResponseMetadata", func_HttpResponseMetadata },
    { "PropertyValueMarshal", func_PropertyValueMarshal },
    { "Language", func_Language },
    { "MediaSessionManager", func_MediaSessionManager },
    { "NotificationData", func_NotificationData },
    { "NumberFormatting", func_NumberFormatting },
    { "PropertyValueArray", func_PropertyValueArray },
    { "PackageManager", func_PackageManager },
    { "ParameterizedIid", func_ParameterizedIid },
    { "PdfRenderer", func_PdfRenderer },
    { "PenDevice", func_PenDevice },
    { "PowerManager", func_PowerManager },
    { "RoRegistration", func_RoRegistration },
    { "SignedPackage", func_SignedPackage },
    { "ToastCallback", func_ToastCallback },
    { "ToastHistory", func_ToastHistory },
    { "ToastHistoryChild", func_ToastHistoryChild },
    { "ToastNotification", func_ToastNotification },
    { "ToastShell", func_ToastShell },
    { "PropertyValueDouble", func_PropertyValueDouble },
    { "TypeRefProperties", func_TypeRefProperties },
    { "PropertyValueName", func_PropertyValueName },
    { "ValueSet", func_ValueSet },
    { "XmlDocument", func_XmlDocument },

    { 0, 0 }
};
