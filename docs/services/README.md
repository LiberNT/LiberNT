# Service start order

In which order the service manager starts the automatic services, and what a service can rely on when it starts.

## The order

1. The Plug and Play service, `PlugPlay`. The manager waits until it runs, because other services reach devices through it.
2. The groups, in the order of the `List` value in `HKLM\SYSTEM\CurrentControlSet\Control\ServiceGroupOrder`.
3. Services in a group that is not in that list.
4. Services without a group.
5. Later, services marked as delayed.

The services of one step start together, on threads of a pool. Within a group, services with a tag are queued first, in the order of the tags, but that does not decide which one is ready first.

## What the manager waits for

The manager goes on to the next step when it has sent the start command to every service of the step, or that service has failed. It does **not** wait until they run. A service in a later group can start while one in an earlier group is still starting.

If your service needs another one, say so:

- `DependOnService` starts the other service first and waits until it runs. After 30 seconds, or when it fails, your service does not start and reports `ERROR_SERVICE_DEPENDENCY_FAIL`. The value `ServicesPipeTimeout` changes the time.
- `DependOnGroup` is not checked yet. Name the services instead.

In safe mode only the services allowed for it start.

## Source

`ScmAutoStartServices`, `ScmStartDependencies` and `ScmWaitForDependency` in `base/system/services/database.c`, and the group list in `groupdb.c`.
