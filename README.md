# TaskbarIconFix

Эксперимент для Windows 11 x64. Иногда после переключения виртуальных рабочих столов кнопка приложения остаётся на панели задач, но вместо значка виден фон.

Цель: обнаружить пустую область на экране, запросить перерисовку только соответствующего `Image` и проверить результат по пикселям. Без перезапуска Проводника и без Windhawk.

Исходное наблюдение на Windows 11 26H2, 26300.10251, вертикальная панель слева, масштаб 200%: у пропавших значков есть `BitmapImage` 32×32, `Opacity=1`, `Visibility=Visible`. При отдельной отрисовке через `RenderTargetBitmap` изображение есть. Причина сбоя пока не установлена.

Связанные материалы: [обсуждение на Microsoft Tech Community](https://techcommunity.microsoft.com/discussions/windows11/win11-taskbar-icons-for-running-apps-disappear-after-switching-virtual-desktops/4570183), [исторический обход через Visibility в Windhawk](https://github.com/ramensoftware/windhawk-mods/blob/main/mods/taskbar-disappearing-icon-fix-win11.wh.cpp).
