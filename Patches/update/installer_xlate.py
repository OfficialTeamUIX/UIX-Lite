"""Text for the standalone installer, in retail Xlate section order."""

import struct


KEYS = ("UIX_SETUP_MENU", "UIX_SETUP_INSTALL", "UIX_SETUP_RESTORE",
        "UIX_SETUP_ONE", "UIX_SETUP_TWO", "UIX_SETUP_EXIT",
        "UIX_INSTALL_DONE", "UIX_UPDATE_DONE", "UIX_RESTORE_DONE",
        "UIX_RECOVER_INSTALL", "UIX_RECOVER_RESTORE", "UIX_RECOVER_BLOCKED",
        "UIX_CHECK_INSTALL", "UIX_REPAIR_ASK", "UIX_REPAIR_RECOVER",
        "UIX_REPAIR_UNDONE", "UIX_REPAIR_DONE", "UIX_REPAIR_SKIPPED",
        "UIX_REPAIR_FAILED", "UIX_CHECK_FAILED", "UIX_UPDATE_CONFIRM")

STRINGS = {
    "English": (
        ("UIX Lite Installer:", "Install or Update UIX Lite.", "Restore MS Dash 5960.", "Select an option."),
        "This will install or update UIX Lite to the latest version.",
        "This will restore the original Xbox Dashboard (5960) and remove any UIX Lite dashboard files.",
        "Do you want to continue?", ("Option 1", "Option 2", "Exit"),
    ),
    "Japanese": (
        ("UIX Lite インストーラー：", "UIX Lite の導入・更新", "純正ダッシュ 5960 を復元", "項目を選んでください。"),
        "UIX Lite の最新版をインストールまたは更新します。",
        "純正 Xbox ダッシュボード（5960）を復元します。UIX Lite がインストールされている場合、そのダッシュボードファイルは削除されます。",
        "続行しますか？", ("選択 1", "選択 2", "終了"),
    ),
    "German": (
        ("UIX Lite-Installer:", "UIX Lite-Installation/Update", "MS Dash 5960 zurücksetzen", "Option auswählen."),
        "UIX Lite wird installiert oder auf den neuesten Stand gebracht.",
        "Das Original-Xbox-Dashboard (5960) wird wiederhergestellt. Vorhandene UIX Lite-Dashboarddateien werden entfernt.",
        "Möchten Sie fortfahren?", ("Option 1", "Option 2", "Ende"),
    ),
    "French": (
        ("Installation d’UIX Lite :", "Installer ou mettre à jour", "Restaurer MS Dash 5960", "Choisissez une option."),
        "UIX Lite sera installé ou mis à jour vers la dernière version.",
        "Le tableau de bord Xbox d’origine (5960) sera restauré. Les fichiers du tableau de bord UIX Lite seront supprimés s’ils existent.",
        "Voulez-vous continuer ?", ("Option 1", "Option 2", "Quitter"),
    ),
    "Spanish": (
        ("Instalador de UIX Lite:", "Instalar o actualizar UIX Lite", "Restaurar MS Dash 5960", "Elige una opción."),
        "Se instalará o actualizará UIX Lite a la última versión.",
        "Se restaurará el menú Xbox original (5960). Si UIX Lite está instalado, se eliminarán sus archivos del menú.",
        "¿Quieres continuar?", ("Opción 1", "Opción 2", "Salir"),
    ),
    "Italian": (
        ("Installazione di UIX Lite:", "Installa o aggiorna UIX Lite", "Ripristina MS Dash 5960", "Scegli un’opzione."),
        "UIX Lite verrà installato o aggiornato alla versione più recente.",
        "La dashboard Xbox originale (5960) verrà ripristinata. Se UIX Lite è installato, i suoi file della dashboard verranno rimossi.",
        "Vuoi continuare?", ("Scelta 1", "Scelta 2", "Esci"),
    ),
    "Korean": (
        ("UIX Lite 설치:", "UIX Lite 설치/업데이트", "대시보드 5960 복원", "옵션을 선택하세요."),
        "UIX Lite를 최신 버전으로 설치하거나 업데이트합니다.",
        "원래 Xbox 대시보드(5960)를 복원합니다. UIX Lite가 설치되어 있으면 해당 대시보드 파일이 제거됩니다.",
        "계속하시겠습니까?", ("옵션 1", "옵션 2", "종료"),
    ),
    "TChinese": (
        ("UIX Lite 安裝程式：", "安裝或更新 UIX Lite", "還原儀表板 5960", "請選擇一個選項。"),
        "將安裝或更新至最新版的 UIX Lite。",
        "將還原原始 Xbox 儀表板（5960）。如已安裝 UIX Lite，將移除其儀表板檔案。",
        "是否繼續？", ("選項 1", "選項 2", "離開"),
    ),
    "Portuguese": (
        ("Instalador do UIX Lite:", "Instalar ou atualizar UIX Lite", "Restaurar MS Dash 5960", "Selecione uma opção."),
        "O UIX Lite será instalado ou atualizado para a versão mais recente.",
        "O painel Xbox original (5960) será restaurado. Se o UIX Lite estiver instalado, os arquivos do seu painel serão removidos.",
        "Deseja continuar?", ("Opção 1", "Opção 2", "Sair"),
    ),
}

COMPLETION = {
    "English": ("UIX Lite was successfully installed.", "UIX Lite was successfully updated.",
                "The original Xbox Dashboard (5960) was successfully restored."),
    "Japanese": ("UIX Lite のインストールが完了しました。", "UIX Lite の更新が完了しました。",
                 "純正 Xbox ダッシュボード（5960）の復元が完了しました。"),
    "German": ("UIX Lite wurde erfolgreich installiert.", "UIX Lite wurde erfolgreich aktualisiert.",
               "Das Original-Xbox-Dashboard (5960) wurde erfolgreich wiederhergestellt."),
    "French": ("UIX Lite a bien été installé.", "UIX Lite a bien été mis à jour.",
               "Le tableau de bord Xbox d’origine (5960) a bien été restauré."),
    "Spanish": ("UIX Lite se instaló correctamente.", "UIX Lite se actualizó correctamente.",
                "El menú Xbox original (5960) se restauró correctamente."),
    "Italian": ("UIX Lite è stato installato correttamente.", "UIX Lite è stato aggiornato correttamente.",
                "La dashboard Xbox originale (5960) è stata ripristinata correttamente."),
    "Korean": ("UIX Lite가 성공적으로 설치되었습니다.", "UIX Lite가 성공적으로 업데이트되었습니다.",
               "원래 Xbox 대시보드(5960)가 성공적으로 복원되었습니다."),
    "TChinese": ("已成功安裝 UIX Lite。", "已成功更新 UIX Lite。",
                 "已成功還原原始 Xbox 儀表板（5960）。"),
    "Portuguese": ("O UIX Lite foi instalado com sucesso.", "O UIX Lite foi atualizado com sucesso.",
                   "O painel Xbox original (5960) foi restaurado com sucesso."),
}

RECOVERY = {
    "English": (
        "An installation or update was interrupted.||Restore the previous dashboard from the backup?",
        "The original Xbox Dashboard restore was interrupted.||Undo the restore using the backup?",
        "Setup stopped because it couldn’t verify the recovery records. Existing backups were left in place.",
    ),
    "Japanese": (
        "インストールまたは更新が中断されました。||バックアップから以前のダッシュボードを復元しますか？",
        "純正 Xbox ダッシュボードの復元が中断されました。||バックアップを使って復元前の状態に戻しますか？",
        "復旧記録を確認できないため、セットアップを停止しました。既存のバックアップはそのままです。",
    ),
    "German": (
        "Die Installation oder das Update wurde unterbrochen.||Vorheriges Dashboard aus der Sicherung wiederherstellen?",
        "Die Wiederherstellung des Original-Xbox-Dashboards wurde unterbrochen.||Mit der Sicherung rückgängig machen?",
        "Setup wurde gestoppt, da die Wiederherstellungsdaten nicht geprüft werden konnten. Vorhandene Sicherungen blieben erhalten.",
    ),
    "French": (
        "L’installation ou la mise à jour a été interrompue.||Rétablir le tableau de bord précédent à partir de la sauvegarde ?",
        "La restauration du tableau de bord Xbox d’origine a été interrompue.||Annuler la restauration à partir de la sauvegarde ?",
        "L’installation s’est arrêtée faute de pouvoir vérifier les données de récupération. Les sauvegardes ont été conservées.",
    ),
    "Spanish": (
        "Se interrumpió la instalación o actualización.||¿Restaurar el menú anterior desde la copia de seguridad?",
        "Se interrumpió la restauración del menú Xbox original.||¿Deshacerla con la copia de seguridad?",
        "La instalación se detuvo al no poder verificar los datos de recuperación. Se conservaron las copias existentes.",
    ),
    "Italian": (
        "L’installazione o l’aggiornamento è stato interrotto.||Ripristinare la dashboard precedente dal backup?",
        "Il ripristino della dashboard Xbox originale è stato interrotto.||Annullarlo usando il backup?",
        "L’installazione si è fermata perché non è stato possibile verificare i dati di recupero. I backup sono rimasti intatti.",
    ),
    "Korean": (
        "설치 또는 업데이트가 중단되었습니다.||백업에서 이전 대시보드를 복원하시겠습니까?",
        "원래 Xbox 대시보드 복원이 중단되었습니다.||백업을 사용해 복원 전으로 되돌리시겠습니까?",
        "복구 기록을 확인하지 못해 설치가 중단되었습니다. 기존 백업은 그대로 보존되었습니다.",
    ),
    "TChinese": (
        "安裝或更新已中斷。||要從備份還原先前的儀表板嗎？",
        "原始 Xbox 儀表板的還原已中斷。||要使用備份取消這次還原嗎？",
        "安裝程式無法驗證復原記錄，因此已停止。現有的備份已保留。",
    ),
    "Portuguese": (
        "A instalação ou atualização foi interrompida.||Restaurar o painel anterior usando o backup?",
        "A restauração do painel Xbox original foi interrompida.||Desfazer a restauração usando o backup?",
        "A instalação parou porque não foi possível verificar os registros de recuperação. Os backups existentes foram mantidos.",
    ),
}


REPAIR = {
    "English": (
        "Checking the current installation...",
        "Some original Xbox Dashboard (5960) files are missing or differ from the originals.||Replace them with original 5960 copies?",
        "The 5960 file repair was interrupted.||Undo the repair and restore the previous files?",
        "The interrupted 5960 repair was undone. The previous file state was restored.",
        "UIX Lite is up to date. The affected 5960 files were repaired.",
        "UIX Lite is up to date. The optional 5960 repair was skipped.",
        "UIX Lite is up to date. The 5960 repair could not finish. Keep the backups.",
        "UIX Lite is up to date. The original 5960 files could not be checked.",
    ),
    "Japanese": (
        "現在のインストールを確認しています...",
        "純正ダッシュボード（5960）の一部のファイルがないか、内容が異なります。||純正ファイルに戻しますか？",
        "5960 ファイルの修復が中断されました。||修復前の状態に戻しますか？",
        "中断された 5960 の修復を取り消し、修復前の状態に戻しました。",
        "UIX Lite は最新です。5960 ファイルを修復しました。",
        "UIX Lite は最新です。任意の 5960 修復は行いませんでした。",
        "UIX Lite は最新です。5960 の修復を完了できませんでした。バックアップを保管してください。",
        "UIX Lite は最新です。純正の 5960 ファイルを確認できませんでした。",
    ),
    "German": (
        "Aktuelle Installation wird geprüft...",
        "Dateien des Xbox-Dashboards (5960) fehlen oder wurden geändert.||Durch Originaldateien ersetzen?",
        "Die Reparatur der 5960-Dateien wurde unterbrochen.||Den vorherigen Zustand wiederherstellen?",
        "Die unterbrochene 5960-Reparatur wurde rückgängig gemacht. Der vorherige Zustand wurde wiederhergestellt.",
        "UIX Lite ist aktuell. Die betroffenen 5960-Dateien wurden repariert.",
        "UIX Lite ist aktuell. Die optionale 5960-Reparatur wurde übersprungen.",
        "UIX Lite ist aktuell. Die 5960-Reparatur wurde nicht abgeschlossen. Bewahren Sie die Sicherungen auf.",
        "UIX Lite ist aktuell. Die Originaldateien von 5960 konnten nicht geprüft werden.",
    ),
    "French": (
        "Vérification de l’installation...",
        "Des fichiers du tableau de bord Xbox (5960) manquent ou diffèrent des originaux.||Les remplacer par les originaux ?",
        "La réparation des fichiers 5960 a été interrompue.||Rétablir l’état précédent ?",
        "La réparation 5960 a été annulée. L’état précédent a été rétabli.",
        "UIX Lite est à jour. Les fichiers 5960 concernés ont été réparés.",
        "UIX Lite est à jour. La réparation facultative de 5960 a été ignorée.",
        "UIX Lite est à jour. La réparation 5960 a échoué. Conservez les sauvegardes.",
        "UIX Lite est à jour. Les fichiers 5960 d’origine n’ont pas pu être vérifiés.",
    ),
    "Spanish": (
        "Comprobando la instalación actual...",
        "Faltan archivos del menú Xbox (5960) o difieren de los originales.||¿Reemplazarlos por los originales?",
        "Se interrumpió la reparación de los archivos 5960.||¿Restaurar el estado anterior?",
        "Se deshizo la reparación de 5960. Se restauró el estado anterior.",
        "UIX Lite está al día. Se repararon los archivos 5960 afectados.",
        "UIX Lite está al día. Se omitió la reparación opcional de 5960.",
        "UIX Lite está al día. No se completó la reparación de 5960. Conserva las copias.",
        "UIX Lite está al día. No se pudieron comprobar los archivos originales de 5960.",
    ),
    "Italian": (
        "Verifica dell’installazione in corso...",
        "Alcuni file della dashboard Xbox (5960) mancano o differiscono dagli originali.||Sostituirli con gli originali?",
        "La riparazione dei file 5960 è stata interrotta.||Ripristinare lo stato precedente?",
        "La riparazione 5960 è stata annullata. È stato ripristinato lo stato precedente.",
        "UIX Lite è aggiornato. I file 5960 interessati sono stati riparati.",
        "UIX Lite è aggiornato. La riparazione facoltativa di 5960 è stata saltata.",
        "UIX Lite è aggiornato. Riparazione 5960 incompleta. Conserva i backup.",
        "UIX Lite è aggiornato. Impossibile verificare i file originali di 5960.",
    ),
    "Korean": (
        "현재 설치 상태를 확인하고 있습니다...",
        "Xbox 대시보드(5960) 파일 일부가 없거나 원본과 다릅니다.||원본 파일로 교체하시겠습니까?",
        "5960 파일 복구가 중단되었습니다.||복구 전 상태로 되돌리시겠습니까?",
        "중단된 5960 복구를 취소하고 이전 상태로 되돌렸습니다.",
        "UIX Lite는 최신 상태입니다. 해당 5960 파일을 복구했습니다.",
        "UIX Lite는 최신 상태입니다. 선택 사항인 5960 복구를 건너뛰었습니다.",
        "UIX Lite는 최신 상태입니다. 5960 복구를 완료하지 못했습니다. 백업을 보관하세요.",
        "UIX Lite는 최신 상태입니다. 원본 5960 파일을 확인하지 못했습니다.",
    ),
    "TChinese": (
        "正在檢查目前的安裝...",
        "部分 Xbox 儀表板（5960）檔案遺失或與原始檔不同。||要以原始檔取代嗎？",
        "5960 檔案修復已中斷。||要復原到修復前的狀態嗎？",
        "已取消中斷的 5960 修復，並還原修復前的狀態。",
        "UIX Lite 已是最新版。受影響的 5960 檔案已修復。",
        "UIX Lite 已是最新版。已略過選用的 5960 修復。",
        "UIX Lite 已是最新版。無法完成 5960 修復。請保留備份。",
        "UIX Lite 已是最新版。無法檢查原始 5960 檔案。",
    ),
    "Portuguese": (
        "Verificando a instalação atual...",
        "Há arquivos do painel Xbox (5960) ausentes ou diferentes dos originais.||Substituir pelos originais?",
        "O reparo dos arquivos 5960 foi interrompido.||Restaurar o estado anterior?",
        "O reparo do 5960 foi desfeito. O estado anterior foi restaurado.",
        "O UIX Lite está atualizado. Os arquivos 5960 afetados foram reparados.",
        "O UIX Lite está atualizado. O reparo opcional do 5960 foi ignorado.",
        "O UIX Lite está atualizado. O reparo do 5960 não terminou. Guarde os backups.",
        "O UIX Lite está atualizado. Não foi possível verificar os arquivos originais do 5960.",
    ),
}


UPDATE_CONFIRMATION = {
    "English": "This will update UIX Lite to the current version.",
    "Japanese": "UIX Lite を現行バージョンに更新します。",
    "German": "UIX Lite wird auf die aktuelle Version aktualisiert.",
    "French": "UIX Lite sera mis à jour vers la version actuelle.",
    "Spanish": "UIX Lite se actualizará a la versión actual.",
    "Italian": "UIX Lite verrà aggiornato alla versione attuale.",
    "Korean": "UIX Lite를 현재 버전으로 업데이트합니다.",
    "TChinese": "將 UIX Lite 更新至目前版本。",
    "Portuguese": "O UIX Lite será atualizado para a versão atual.",
}


def add_installer_translations(data, table_off, base):
    """Use space from comments while keeping section offsets and sizes fixed."""
    changed = set()
    for index, (language, (menu, install, restore, question, buttons)) in enumerate(STRINGS.items(), 11):
        entry = table_off + index * 0x38
        raw, size, name = struct.unpack_from("<III", data, entry + 12)
        name_start = name - base
        expected_name = (language + "Xlate\0").encode("ascii")
        if data[name_start:name_start + len(expected_name)] != expected_name:
            raise SystemExit(f"unexpected Xlate section: {language}")
        top = data[raw:raw + size].decode("utf-16")
        header, remainder = top.split("\r\n", 1)
        comments, strings = remainder.split('; Global Strings', 1)
        if not header.startswith("[Strings]") or any(
                line.strip() and not line.lstrip().startswith(";") for line in comments.splitlines()):
            raise SystemExit(f"unexpected Xlate preamble: {language}")

        title, first, second, instruction = menu
        menu_value = f"{title}||1. {first}|2. {second}|||{instruction}"
        paragraph = "||"
        values = (menu_value, install + paragraph + question, restore + paragraph + question,
                  *buttons, *COMPLETION[language], *RECOVERY[language], *REPAIR[language],
                  UPDATE_CONFIRMATION[language] + paragraph + question)
        if len(values) != len(KEYS):
            raise SystemExit(f"missing installer translation: {language}")
        added = "".join(f'{key}="{value}"\r\n' for key, value in zip(KEYS, values)).encode("utf-16le")
        spare = len(comments.encode("utf-16le"))
        retained = []
        for line in ('; Global Strings' + strings).splitlines(keepends=True):
            encoded = line.encode("utf-16le")
            if spare < len(added) + 6 and line.lstrip().startswith(";"):
                spare += len(encoded)
            else:
                retained.append(encoded)
        start = raw + 2 + len((header + "\r\n").encode("utf-16le"))
        if len(added) + 6 > spare:
            raise SystemExit(f"installer messages exceed Xlate comment space: {language}")
        padding = b";\0" + b" \0" * ((spare - len(added) - 6) // 2) + b"\r\0\n\0"
        payload = added + padding + b"".join(retained)
        if len(payload) != raw + size - start:
            raise SystemExit(f"installer messages changed Xlate section size: {language}")
        data[start:raw + size] = payload
        changed.add(entry)
    return changed
