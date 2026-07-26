pvz2_launcher = executable('pvz2_launcher',
	'loader.c',
	'../main_executable/bionic_compat.c',
	'jvm/jvm.c',
	'../wrapper/wrapper.c',
	'libjvm-sexyapp.c',
	'And64InlineHook/And64InlineHook.cpp',
	'hooks/hooks.cpp',
	dependencies: [
		dependency('egl'),
		dependency('glesv2'),
		dependency('sdl3')
	],
	link_with: [
		dl_bio,
		c_bio,
		log_bio,
		libopensles
	],
	export_dynamic: true)
