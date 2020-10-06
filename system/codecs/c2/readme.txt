This contains the c2 version of emulator's hardware decoders

decoders/ contains h264 and vpx decoders
for now, the vpx is copied from c2 sw vpx directly,
need to modify it to work with host side hw decoder
decoders/base is copied from c2 common as well, since
we are going to customize quite a bit.

store/ the store that creates decoders
this is also copied from c2, modified a bit

service/ the hidl service that required by platform;
to actually get it work, need to set this in file_contexts
/vendor/bin/hw/android\.hardware\.media\.c2@1\.0-service-goldfish u:object_r:mediacodec_exec:s0

