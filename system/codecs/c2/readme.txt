This contains the c2 version of emulator's hardware decoders

decoders/ contains h264 and vpx decoders
common/ common libraries used by decoders
service/ the hidl service that required by platform;
to actually get it work, need to set this in file_contexts
/vendor/bin/hw/android\.hardware\.media\.c2@1\.0-service-goldfish u:object_r:mediacodec_exec:s0

store/ the store that creates decoders
