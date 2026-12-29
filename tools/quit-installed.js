ObjC.import('AppKit')

function run(argv) {
  // 同一标识可以同时运行多个副本，只退出这次安装将覆盖的可执行文件。
  const target = $(argv[0] + '/Contents/MacOS/TTPlayer').stringByResolvingSymlinksInPath
  function instances() {
    const apps = $.NSRunningApplication.runningApplicationsWithBundleIdentifier('com.github.Ginkgo-Biloba.ttplayer')
    const matches = []
    for (let i = 0; i < apps.count; ++i) {
      const app = apps.objectAtIndex(i)
      if (!app.isTerminated && app.executableURL.path.stringByResolvingSymlinksInPath.isEqualToString(target))
        matches.push(app)
    }
    return matches
  }

  function waitForExit(apps, seconds) {
    const deadline = Date.now() + seconds * 1000
    while (apps.some(app => !app.isTerminated) && Date.now() < deadline)
      $.NSRunLoop.currentRunLoop.runUntilDate($.NSDate.dateWithTimeIntervalSinceNow(0.1))
  }

  const apps = instances()
  if (!apps.length) return
  console.log('安装前正在退出「' + argv[0] + '」。')
  // 正常退出会通过 applicationWillTerminate 保存播放列表与窗口布局。
  for (const app of apps) app.terminate
  waitForExit(apps, 5)
  const remaining = apps.filter(app => !app.isTerminated)
  if (remaining.length) {
    console.log('播放器未及时退出，正在强制结束，未保存的状态可能丢失。')
    for (const app of remaining) app.forceTerminate
    waitForExit(remaining, 2)
  }
  if (instances().length) throw new Error('目标播放器仍在运行，已停止安装。')
}
