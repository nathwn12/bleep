# Store packages in Bleep 0.1.1

The Store view (**View → Microsoft Store apps**) uses Windows Runtime directly. [native/store.c](../native/store.c) owns the C interface declarations, package discovery and removal. [src/ui/ui.blood](../src/ui/ui.blood) starts the worker and checks registration after removal.

## Inventory

`bleep_store_start` runs the export on a worker. `bl_activate` initializes WinRT, obtains the activation factory for `Windows.Management.Deployment.PackageManager` and queries the activated object for `IPackageManager`.

`bl_collect` calls `FindPackagesByUserSecurityId` with a null SID for the current user's packages. If the process is elevated and `IPackageManager9` is available, it also tries `FindProvisionedPackages`. The UTF-8 tab-separated export has 11 columns: package full name, family name, display name, publisher, version, install location, `IsUser`, `IsMachine`, package type, installed date (`InstalledDate`) and logical size in bytes (`SizeBytes`). Unknown fields stay blank. The flags identify the enumeration passes. They do not establish which users have the package or whether Windows permits removal.

## Removal contract

Keep the full package name from `Store\` in the app source. Display names and family names cannot identify a specific version and architecture. `bleep_store_remove(full_name, 0)` checks registration; a nonzero `apply` requests `RemovePackageAsync`. This path does not deprovision packages for future users.

| Result | Meaning |
| ---: | --- |
| 1 | Lookup succeeded in preflight; on apply, removal completed. |
| 2 | Removal still running at the poll bound. Check registration again. |
| -1 | Empty name or length of at least 512 UTF-16 code units. |
| -2 | Activation or string creation failed. |
| -3 | Lookup failed or returned no package. |
| -5 | Deployment returned access denied. |
| -6 | Other deployment failure or cancellation. |

The native call polls up to 2400 times with 50 ms sleeps (about 120 s). Completion now returns `1`, still-running returns `2`, and not-found stays `-3`, so the three outcomes are distinguishable. The UI treats a subsequent `-3` as deregistration, although that code also covers lookup errors. For an ambiguous result, refresh inventory and verify the exact package independently. Deprovisioning for future users is not offered (the current process path does not deprovision).

## SDK reference


Historical Windows SDK 10.0.26100.0 reference. Compare declarations against `windows.management.deployment.h`, `windows.applicationmodel.h` and `AsyncInfo.h`. The current implementation queries `IAsyncInfo` before polling status; runtime verification of Store removal on a disposable machine is still outstanding.

Every WinRT interface vtable starts with slots **0–2 = IUnknown** (`QueryInterface`, `AddRef`, `Release`) and **3–5 = IInspectable** (`GetIids`, `GetRuntimeClassName`, `GetTrustLevel`). All method slots below are 0-based and were read directly from `winrt\*.h`.

| Interface | IID | Slots 6+ (in declaration order) |
|---|---|---|
| `IActivationFactory` | `00000035-0000-0000-C000-000000000046` | 6 `ActivateInstance(IInspectable**)` |
| `IAsyncInfo` | `00000036-0000-0000-C000-000000000046` | 6 `get_Id`, 7 `get_Status(AsyncStatus*)`, 8 `get_ErrorCode(HRESULT*)`, 9 `Cancel`, 10 `Close` |
| `IPackageManager` | `9a7d4b65-5e8f-4fc7-a2e5-7f6925cb8b53` | 6 `AddPackageAsync`, 7 `UpdatePackageAsync`, **8 `RemovePackageAsync(HSTRING, RemoveOp**)`**, 9 `StagePackageAsync`, 10 `RegisterPackageAsync`, **11 `FindPackages(PackageIterable**)`**, 12 `FindPackagesByUserSecurityId`, 13 `FindPackagesByNamePublisher`, 14 `FindPackagesByUserSecurityIdNamePublisher`, 15 `FindUsers`, 16 `SetPackageState`, 17 `FindPackageByPackageFullName`, **18 `CleanupPackageForUserAsync(HSTRING name, HSTRING sid, RemoveOp**)`**, 19 `FindPackagesByPackageFamilyName`, 20 `FindPackagesByUserSecurityIdPackageFamilyName`, 21 `FindPackageByUserSecurityIdPackageFullName` |
| `IPackageManager2` | `f7aad08d-0840-46f2-b5d8-cad47693a095` | **6 `RemovePackageWithOptionsAsync(HSTRING fullName, UINT32 removalOptions, RemoveOp**)`**, 7 `StagePackageWithOptionsAsync`, 8 `RegisterPackageByFullNameAsync`, 9 `FindPackagesWithPackageTypes`, 10 `FindPackagesByUserSecurityIdWithPackageTypes`, 11 `FindPackagesByNamePublisherWithPackageTypes`, 12 `FindPackagesByUserSecurityIdNamePublisherWithPackageTypes`, 13 `FindPackagesByPackageFamilyNameWithPackageTypes`, 14 `FindPackagesByUserSecurityIdPackageFamilyNameWithPackageTypes`, 15 `StageUserDataAsync` |
| `IIterable<IPackage*>` | `69ad6aa7-0c49-5f27-a5eb-ef4d59467b6d` | 6 `First(PackageIterator**)` |
| `IIterator<IPackage*>` | `0217f069-025c-5ee6-a87f-e782e3b623ae` | 6 `get_Current(IPackage**)`, 7 `get_HasCurrent(boolean*)`, 8 `MoveNext(boolean*)`, 9 `GetMany` |
| `IPackage` | `163c792f-bd75-413c-bf23-b1fe7b95d825` | 6 `get_Id(IPackageId**)`, 7 `get_InstalledLocation`, 8 `get_IsFramework`, 9 `get_Dependencies` |
| `IPackageId` | `1adb665e-37c7-4790-9980-dd7ae74e8bb2` | 6 `get_Name`, 7 `get_Version`, 8 `get_Architecture`, 9 `get_ResourceId`, 10 `get_Publisher`, 11 `get_PublisherId`, **12 `get_FullName(HSTRING*)`**, 13 `get_FamilyName` |
| `IAsyncOperationWithProgress<DeploymentResult, DeploymentProgress>` | `5a97aab7-b6ea-55ac-a5dc-d5b164d94e94` | 6 `put_Progress`, 7 `get_Progress`, 8 `put_Completed`, 9 `get_Completed`, 10 `GetResults(IDeploymentResult**)` |
| `IDeploymentResult` | `2563b9ae-b77d-4c1f-8a7b-20e6ad515ef3` | 6 `get_ErrorText(HSTRING*)`, 7 `get_ActivityId` (GUID), 8 `get_ExtendedErrorCode(HRESULT*)` |
