#!/usr/bin/env python3
"""Tabelle dei metodi delle interfacce DirectX più usate dai giochi Windows degli anni '90
(DirectX 3-5), nell'ordine in cui compaiono nella tabella dei metodi dell'oggetto.

Servono a dare un nome alle chiamate del tipo `call [registro+0x64]`: il metodo numero n sta
allo spostamento n*4. Usato da ricognizione_pe.py; da solo stampa una tabella:

    python3 interfacce_directx.py IDirectDrawSurface
"""
import argparse
import sys

_IUNKNOWN = ['QueryInterface', 'AddRef', 'Release']

INTERFACCE = {
    'IUnknown': _IUNKNOWN,
    # IDirectDraw e IDirectDraw2 (il 2 aggiunge GetAvailableVidMem)
    'IDirectDraw': _IUNKNOWN + [
        'Compact', 'CreateClipper', 'CreatePalette', 'CreateSurface', 'DuplicateSurface',
        'EnumDisplayModes', 'EnumSurfaces', 'FlipToGDISurface', 'GetCaps', 'GetDisplayMode',
        'GetFourCCCodes', 'GetGDISurface', 'GetMonitorFrequency', 'GetScanLine',
        'GetVerticalBlankStatus', 'Initialize', 'RestoreDisplayMode', 'SetCooperativeLevel',
        'SetDisplayMode', 'WaitForVerticalBlank', 'GetAvailableVidMem'],
    # IDirectDrawSurface, 2 e 3 (il 2 aggiunge gli ultimi tre, il 3 SetSurfaceDesc)
    'IDirectDrawSurface': _IUNKNOWN + [
        'AddAttachedSurface', 'AddOverlayDirtyRect', 'Blt', 'BltBatch', 'BltFast',
        'DeleteAttachedSurface', 'EnumAttachedSurfaces', 'EnumOverlayZOrders', 'Flip',
        'GetAttachedSurface', 'GetBltStatus', 'GetCaps', 'GetClipper', 'GetColorKey', 'GetDC',
        'GetFlipStatus', 'GetOverlayPosition', 'GetPalette', 'GetPixelFormat', 'GetSurfaceDesc',
        'Initialize', 'IsLost', 'Lock', 'ReleaseDC', 'Restore', 'SetClipper', 'SetColorKey',
        'SetOverlayPosition', 'SetPalette', 'Unlock', 'UpdateOverlay', 'UpdateOverlayDisplay',
        'UpdateOverlayZOrder', 'GetDDInterface', 'PageLock', 'PageUnlock', 'SetSurfaceDesc'],
    'IDirectDrawPalette': _IUNKNOWN + ['GetCaps', 'GetEntries', 'Initialize', 'SetEntries'],
    'IDirectDrawClipper': _IUNKNOWN + [
        'GetClipList', 'GetHWnd', 'Initialize', 'IsClipListChanged', 'SetClipList', 'SetHWnd'],
    'IDirectSound': _IUNKNOWN + [
        'CreateSoundBuffer', 'GetCaps', 'DuplicateSoundBuffer', 'SetCooperativeLevel', 'Compact',
        'GetSpeakerConfig', 'SetSpeakerConfig', 'Initialize'],
    'IDirectSoundBuffer': _IUNKNOWN + [
        'GetCaps', 'GetCurrentPosition', 'GetFormat', 'GetVolume', 'GetPan', 'GetFrequency',
        'GetStatus', 'Initialize', 'Lock', 'Play', 'SetCurrentPosition', 'SetFormat', 'SetVolume',
        'SetPan', 'SetFrequency', 'Stop', 'Unlock', 'Restore'],
    'IDirectInput': _IUNKNOWN + [
        'CreateDevice', 'EnumDevices', 'GetDeviceStatus', 'RunControlPanel', 'Initialize'],
    # IDirectInputDevice; il 2 (DirectX 5) aggiunge gli effetti di forza
    'IDirectInputDevice': _IUNKNOWN + [
        'GetCapabilities', 'EnumObjects', 'GetProperty', 'SetProperty', 'Acquire', 'Unacquire',
        'GetDeviceState', 'GetDeviceData', 'SetDataFormat', 'SetEventNotification',
        'SetCooperativeLevel', 'GetObjectInfo', 'GetDeviceInfo', 'RunControlPanel', 'Initialize',
        'CreateEffect', 'EnumEffects', 'GetEffectInfo', 'GetForceFeedbackState',
        'SendForceFeedbackCommand', 'EnumCreatedEffectObjects', 'Escape', 'Poll', 'SendDeviceData'],
    # IDirectPlay2 e IDirectPlay3 (il 3 aggiunge quelli da AddGroupToGroup in poi)
    'IDirectPlay': _IUNKNOWN + [
        'AddPlayerToGroup', 'Close', 'CreateGroup', 'CreatePlayer', 'DeletePlayerFromGroup',
        'DestroyGroup', 'DestroyPlayer', 'EnumGroupPlayers', 'EnumGroups', 'EnumPlayers',
        'EnumSessions', 'GetCaps', 'GetGroupData', 'GetGroupName', 'GetMessageCount',
        'GetPlayerAddress', 'GetPlayerCaps', 'GetPlayerData', 'GetPlayerName', 'GetSessionDesc',
        'Initialize', 'Open', 'Receive', 'Send', 'SetGroupData', 'SetGroupName', 'SetPlayerData',
        'SetPlayerName', 'SetSessionDesc', 'AddGroupToGroup', 'CreateGroupInGroup',
        'DeleteGroupFromGroup', 'EnumConnections', 'EnumGroupsInGroup',
        'GetGroupConnectionSettings', 'InitializeConnection', 'SecureOpen', 'SendChatMessage',
        'SetGroupConnectionSettings', 'StartSession', 'GetGroupFlags', 'GetGroupParent',
        'GetPlayerAccount', 'GetPlayerFlags'],
    'IDirect3D': _IUNKNOWN + [
        'Initialize', 'EnumDevices', 'CreateLight', 'CreateMaterial', 'CreateViewport', 'FindDevice'],
}

# Quanti argomenti ha ogni metodo, senza contare l'oggetto stesso (che è sempre il primo sullo
# stack): nello stesso ordine di INTERFACCE. Serve a winfinto.py per costruire oggetti finti che
# tolgono dallo stack i byte giusti. Dove due versioni della stessa interfaccia differiscono c'è
# una voce a parte (IDirectDraw2: SetDisplayMode ha due argomenti in più).
_U = [2, 0, 0]
ARGOMENTI = {
    'IUnknown': _U,
    'IDirectDraw': _U + [0, 3, 4, 3, 2, 4, 4, 0, 2, 1, 2, 1, 1, 1, 1, 1, 0, 2, 3, 2, 3],
    'IDirectDraw2': _U + [0, 3, 4, 3, 2, 4, 4, 0, 2, 1, 2, 1, 1, 1, 1, 1, 0, 2, 5, 2, 3],
    'IDirectDrawSurface': _U + [1, 1, 5, 3, 5, 2, 2, 3, 2, 2, 1, 1, 1, 2, 1, 1, 2, 1, 1, 1, 2, 0, 4, 1, 0, 1,
                                2, 2, 1, 1, 5, 1, 2, 1, 1, 1, 2],
    'IDirectDrawPalette': _U + [1, 4, 3, 4],
    'IDirectDrawClipper': _U + [3, 1, 2, 1, 2, 2],
    'IDirectSound': _U + [3, 1, 2, 2, 0, 1, 1, 1],
    'IDirectSoundBuffer': _U + [1, 2, 3, 1, 1, 1, 1, 2, 7, 3, 1, 1, 1, 1, 1, 0, 4, 0],
    'IDirectInput': _U + [3, 4, 1, 2, 2],
    'IDirectInputDevice': _U + [1, 3, 2, 2, 0, 0, 2, 4, 1, 1, 2, 3, 1, 2, 3, 4, 3, 2, 1, 1, 3, 1, 0, 4],
    'IDirect3D': _U + [1, 2, 2, 2, 2, 2],
}
INTERFACCE['IDirectDraw2'] = INTERFACCE['IDirectDraw']
for _nome, _arg in ARGOMENTI.items():
    assert len(_arg) == len(INTERFACCE[_nome]), _nome


def nome_metodo(interfaccia, spostamento):
    """Nome del metodo che sta a quello spostamento, oppure 'metodo +0x..' se non è in tabella."""
    metodi = INTERFACCE.get(interfaccia)
    n = spostamento // 4
    if metodi and spostamento % 4 == 0 and 0 <= n < len(metodi):
        return metodi[n]
    return 'metodo +0x%x' % spostamento


def main():
    ap = argparse.ArgumentParser(description='Metodi delle interfacce DirectX con il loro spostamento.')
    ap.add_argument('interfaccia', nargs='?', help='nome (per esempio IDirectDrawSurface); senza, le elenca')
    args = ap.parse_args()
    if not args.interfaccia:
        for nome, metodi in INTERFACCE.items():
            print('%-20s %d metodi' % (nome, len(metodi)))
        return 0
    if args.interfaccia not in INTERFACCE:
        sys.exit('Interfaccia sconosciuta: %s. Disponibili: %s' % (args.interfaccia, ', '.join(INTERFACCE)))
    for n, m in enumerate(INTERFACCE[args.interfaccia]):
        print('+0x%02x  %s' % (n * 4, m))
    return 0


if __name__ == '__main__':
    sys.exit(main())
