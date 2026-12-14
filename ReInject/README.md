# ReInject

Plugin d'effet (AU + VST3) pour macOS 12+ : reseau de feedback a 4 lignes (FDN) couple a une boucle
spectrale (FFT) dans le feedback, pilote par un sequenceur synchronise au tempo.

Compilation : onglet **Actions** de GitHub > "Build ReInject (macOS)" > artefact **ReInject-macOS**.

Installation :
  1. Dezipper ReInject-VST3.zip  -> copier ReInject.vst3 dans  ~/Library/Audio/Plug-Ins/VST3/
  2. Dezipper ReInject-AU.zip    -> copier ReInject.component dans ~/Library/Audio/Plug-Ins/Components/
  3. Terminal :  xattr -cr ~/Library/Audio/Plug-Ins/VST3/ReInject.vst3 ~/Library/Audio/Plug-Ins/Components/ReInject.component
  4. Ableton : Preferences > Plug-ins > Rescan.

Licence : JUCE est sous AGPLv3 / licence commerciale JUCE. Si vous distribuez le binaire, publiez le code source.
