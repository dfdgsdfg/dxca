if host_machine.system() == 'darwin'
  subdir('native')
  subdir('verification')
  subdir('native/scripts')
  if get_option('dxca_ephyra')
    subdir('verification/fuzz')
  endif
elif host_machine.system() == 'windows'
  subdir('integration')
  subdir('conformance/dsound')
endif
