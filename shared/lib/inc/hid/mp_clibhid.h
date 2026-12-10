#pragma once

#include <memory>
#include <mutex>
#include <map>
#include <atomic>
#include <functional>

#include <mp_cstring.h>
#include <mp_clog.h>
#include <mp_elpusk.h>
#include <mp_coperation.h>
#include <hid/mp_clibhid_dev.h>
//#include <chid_bridge.h>


namespace _mp{

    /**
	* @description
    * this class job.
	* single tone type, device manager.
    * 1. when manager detectes a plugin-out device,manager will create & remove device automatically.
	* 2. detect plug in/out device by worker thread. and notify to user by callback function.
    */
    class clibhid
    {
    public:
        typedef std::shared_ptr< clibhid > type_ptr;

        typedef std::pair< clibhid_dev::type_ptr, clibhid_dev_info::type_ptr> pair_ptrs;
        typedef std::map< std::string, clibhid::pair_ptrs > type_map_pair_ptrs;

        /**
        * callback funtion prototype
        * Don't use the member function in this callack function. If use, deadlock!! 
        * @parameter 1'st - inserted devices. 2'nd - removed devices. 3'rd - current device. 4'th - user parameter for callack
        */
        typedef	std::function<void(const clibhid_dev_info::type_set&, const clibhid_dev_info::type_set&, const clibhid_dev_info::type_set&, void*)>	type_callback_pluginout;

    protected:
        enum {
            _const_default_dev_pluginout_check_interval_mmsec = 100
        };

        typedef std::list<clibhid::pair_ptrs> _type_list_pair_ptrs;

        // key is primtive device path 
        // value : list of key device's primitive & compositive(virtual) device clibhid::pair_ptrs
        // the first of value list : MUST BE primtive clibhid::pair_ptrs.
        typedef std::map< std::string, clibhid::_type_list_pair_ptrs > _type_map_list_pair_ptrs;

    public:

        /**
        * @brief create singleton instance of clibhid class.(device manager)
        * @return the instance of clibhid class.
        */
        static clibhid& get_instance();

        /*
        * @brief initialize clibhid instance.
        * 
        *  처음 get_instance() 을 호출 후, 다른 member 를 호출 하기 전에 항상 이 함수를 호출행야 한다,
        *
        *   1. set default device filter to lpu237, lpu238, hidbootloader.
        *
        *   2. create _vhid_api_bridge instance.
        *
        *   3. get the current connected device list.
        *
        *   4. create & open clibhid_dev instatnce. (virtual device - using _vhid_api_bridge instance) and register these to map.
        *
        *   5. create & run device plug in/out thread.( clibhid::_worker_pluginout() )
        *
        * @param set_usb_filter - if this parameter is empty, default filter will be set to lpu237, lpu238, hidbootloader.
        * @return true - ini success
        */
        bool initialize(const _mp::type_set_usb_filter& set_usb_filter = _mp::type_set_usb_filter());

        /*
        * @brief initialize clibhid instance.
        * 
        *  처음 get_instance() 을 호출 후, 다른 member 를 호출 하기 전에 항상 이 함수를 호출행야 한다,
        * 
        *   1. set default device filter to lpu237, lpu238, hidbootloader.
        * 
        *   2. create _vhid_api_bridge instance.
        * 
        *   3. get the current connected device list.
        *
        *   4. create & open clibhid_dev instatnce. (virtual device - using _vhid_api_bridge instance) and register these to map.
        *
        *   5. create & run device plug in/out thread.( clibhid::_worker_pluginout() )
        * 
        * @param b_manual - true : 위 1~2 까지 실행, false : 위 1~5 까지 실행.
        * @prarm b_remove_all_zero_in_report - true : in report 값이 모드 0 이면, 그 수신 in-report 는 무시한다.
        * @return true - ini success 
        */
        bool initialize(bool b_manual);

        ~clibhid();

        bool is_ini() const;

		void set_usb_filter(const _mp::type_set_usb_filter& set_usb_filter);

        void set_dev_pluginout_check_interval(long long ll_mmsec);

        void set_dev_tx_by_api_check_interval(long long ll_mmsec);
        void set_dev_rx_by_api_in_rx_worker_check_interval(long long ll_mmsec);
        void set_dev_rx_q_check_interval(long long ll_mmsec);

        void set_callback_pluginout(clibhid::type_callback_pluginout cb, void* p_user);

        /**
        * @brief in manual mode, before calling this function, you must call update_dev_set_in_manual().
        * 
        *   in auto mode, _worker_pluginout thread will update m_map_cur_list automatically.
        * 
        * @return the current set of device info
        */
        clibhid_dev_info::type_set get_cur_device_set();

        clibhid_dev_info::type_set get_removed_device_set();

        clibhid_dev_info::type_set get_inserted_device_set();

        clibhid_dev::type_wptr get_device(const clibhid_dev_info& dev_info);
        clibhid_dev::type_wptr get_device(const std::string& s_path);
        clibhid_dev::type_wptr get_device(const std::wstring& sw_path);

        /**
        * @description - update m_map_removed_list, m_map_inserted_list and m_map_cur_list.
        * 
        *   ONLY for  in manual mode. 
        * 
        *   this function dose not create a device io instance,
        * 
        * @return - true - changed, false - not changed.
        */
        bool update_dev_set_in_manual();


        chid_bridge::type_ptr get_bridge();

        /**
        * @brief Consider the equipment to be removed
        */
        bool consider_to_be_removed(int n_vid, int n_pid, const std::wstring& s_pis);

        /**
        * @brief Cancel considering the equipment as removed
        */
        bool cancel_considering_dev_as_removed(int n_vid, int n_pid, const std::wstring& s_pis);
        
    protected:
        clibhid();

        /**
        * @brief get device ptr
        * @param primitive or compositive device path
        */
        clibhid_dev::type_wptr _get_device(const std::string& s_path);

        clibhid_dev::type_wptr _get_device(const clibhid_dev_info& dev_info);

        /**
        * @brief get device ptr
        * @param primitive or compositive device path
        */
        clibhid_dev::type_wptr _get_device(const std::wstring& sw_path);

        clibhid_dev_info::type_set _get_cur_device_set();

        clibhid_dev_info::type_set _get_removed_device_set();

        clibhid_dev_info::type_set _get_inserted_device_set();

    protected:

        /**
        * @brief generate _type_map_list_pair_ptrs from clibhid_dev_info::type_set type
        * @return map key : primitive device path
        * @return map value : the first element of list is pair_ptrs of primitive device( the first of pair_ptrs(clibhid_dev::type_ptr) default - clibhid_dev::type_ptr()
        */
        static clibhid::_type_map_list_pair_ptrs _change(const clibhid_dev_info::type_set& set_info);
        static clibhid_dev_info::type_set _change(const clibhid::_type_map_list_pair_ptrs& map_list);

        /**
        * @brief _type_map_list_pair_ptrs -> type_map_pair_ptrs
        * @param map_list : the map key is primitive device path.
        * @return the returned map key is primitive & compositive device path
        */
        static clibhid::type_map_pair_ptrs _change_map_type(const clibhid::_type_map_list_pair_ptrs & map_list);
        
        /**
        * @brief all key of two map is equal?
        */
        static bool _equal_keys(const clibhid::_type_map_list_pair_ptrs& map_a, const clibhid::_type_map_list_pair_ptrs& map_b);

        /**
        * @brief map result = map_a - map_b. this operation is considered with key
        * 
        *   ex) a{1,2,3}, b{2,3,4,5} : _subtract(a,b) = {1}
        */
        static clibhid::_type_map_list_pair_ptrs _subtract(const clibhid::_type_map_list_pair_ptrs& map_a, const clibhid::_type_map_list_pair_ptrs& map_b);
        
        /**
        * @brief if a clibhid_dev::type_ptr item of map is empty(nullptr), create clibhid_dev instance and it insert to map.
        * @param map_list : [in/out] this function will be make up for clibhid_dev::type_ptr item of this parameter
        * @return the number of new created clibhid_dev instance.(including primitive & compositive device )
        */
        static std::pair<size_t,size_t> _make_up_for_map_list_pair_ptrs(clibhid::_type_map_list_pair_ptrs& map_list, chid_bridge* p_hid_api_bridge);

        /**
        * @brief delete all clibhid_dev instance of in the map.
        * @param map_list : [in/out] this function will delete all clibhid_dev instance of in this map.
        * @return the number of deleted clibhid_dev instance.
        */
        static size_t _remove_clibhid_dev_from_map(clibhid::_type_map_list_pair_ptrs& map_list);

        /**
		* @brief detect device plug in & out. this function is for thread.
		*   thread will be started in constructor and stopped in destructor.
        */
        static void _worker_pluginout(clibhid& lib);

        /**
        * @description - update m_map_removed_list, m_map_inserted_list and m_map_cur_list.
        * ONLY for _worker_pluginout. 
        * @return - true - changed, false - not changed.
        */
        bool _update_dev_set();

        /**
		* @brief get current connected device list with hid bridge api and filter.
		*   used in _update_dev_set() and constructor.
        */
        clibhid_dev_info::type_set _get_device_set();

        /**
		* @brief initialize member.
        * 
		*   this is used in constructor only.
        */
        void _ini(const chid_bridge::type_ptr & ptr_bridge = chid_bridge::type_ptr());

    protected:
        bool m_b_manual;

        // virtual hidapi library instance
        //_hid_api_bridge::type_ptr m_ptr_hid_api_bridge;
        chid_bridge::type_ptr m_ptr_hid_api_bridge;

		void* m_p_user;// user parameter for callback(m_cb)
		clibhid::type_callback_pluginout m_cb; // callback function for plugin out.(change of device list)
        std::atomic_llong m_atll_dev_pluginout_check_interval_mmsec;

		bool m_b_ini;//true - ini, false - not ini of this manager
        std::mutex m_mutex;

        // this usb device must be considerated to plugout.
        // protected by m_mutex
        _mp::type_set_usb_id_pis m_set_usb_id_considerated_to_remove;

		std::shared_ptr<std::thread> m_ptr_th_pluginout; //thread for detect plug in/out device.
		std::atomic<bool> m_b_run_th_pluginout; //true - run, false - stop of pluginout thread.

        _mp::type_set_usb_filter m_set_usb_filter; //filtering device list.

        // 현재 연결된 장비의 clibhid_dev, clibhid_dev_info 개체를 저장
        clibhid::_type_map_list_pair_ptrs m_map_cur_list; //this member will be changed after _update_dev_set ().
        
        // 장비의 최종 in/out event 로 연결된 장비의 clibhid_dev_info 개체를 저장
        // clibhid_dev 를 위한 list 요소의 first 는 항상 nullptr 로 사용되지 않는다.
        // _update_device() 에서 update 된다.
        clibhid::_type_map_list_pair_ptrs m_map_inserted_list; //this member will be changed after _update_dev_set ().
        
        // 장비의 최종 in/out event 로 제거된 장비의 clibhid_dev_info 개체를 저장
        clibhid::_type_map_list_pair_ptrs m_map_removed_list; //this member will be changed after _update_dev_set ().

    private://don't call these functions.
        
        clibhid(const clibhid&);
        clibhid& operator= (const clibhid&);
    };
   
    
}